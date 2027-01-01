// Resource-budget regression: scanning an ordinary chart must not retain a
// full timeline/note graph. Inputs are allocated before measurement; requested
// live C++ heap is tracked separately from any throughput benchmark.
#include "../src/Parser.h"
#include "../src/Modifier.h"
#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <new>

namespace {
bool measuring = false;
std::size_t liveBytes = 0, peakBytes = 0, allocationCount = 0;
std::size_t largeAllocationCount = 0;
std::atomic_bool *cancelTarget = nullptr;
std::size_t cancelAtAllocation = 0;
// The allocation prefix must preserve ordinary operator new's ABI alignment;
// on macOS ARM this can exceed alignof(std::max_align_t).
struct alignas(__STDCPP_DEFAULT_NEW_ALIGNMENT__) Allocation { std::size_t measuredBytes; };
}

void *operator new(std::size_t bytes) {
  auto *allocation = static_cast<Allocation *>(
      std::malloc(sizeof(Allocation) + std::max(std::size_t{1}, bytes)));
  if (!allocation) throw std::bad_alloc();
  allocation->measuredBytes = measuring ? bytes : 0;
  if (measuring) {
    ++allocationCount;
    if (bytes >= 128 * 1024) ++largeAllocationCount;
    if (cancelTarget && allocationCount == cancelAtAllocation) *cancelTarget = true;
  }
  liveBytes += allocation->measuredBytes;
  peakBytes = std::max(peakBytes, liveBytes);
  return allocation + 1;
}
void *operator new[](std::size_t bytes) { return ::operator new(bytes); }
void operator delete(void *pointer) noexcept {
  if (!pointer) return;
  auto *allocation = static_cast<Allocation *>(pointer) - 1;
  liveBytes -= allocation->measuredBytes;
  std::free(allocation);
}
void operator delete[](void *pointer) noexcept { ::operator delete(pointer); }
void operator delete(void *pointer, std::size_t) noexcept { ::operator delete(pointer); }
void operator delete[](void *pointer, std::size_t) noexcept { ::operator delete(pointer); }

int testWorkspaceReuse() {
  const auto path = std::filesystem::temp_directory_path() /
      ("bms-workspace-" + std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count()) + ".bms");
  struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); }
  } cleanup{path};
  const auto writeChart = [&](std::size_t padding) {
    std::ofstream file(path, std::ios::binary);
    file << "#CHARSET UTF-8\n#TITLE reusable buffers\n#BPM 120\n#00111:01\n*"
         << std::string(padding, 'x') << '\n';
  };
  writeChart(256 * 1024);
  std::atomic_bool cancelled{false};
  {
    bms_parser::ScanWorkspace workspace;
    bms_parser::Parser first;
    measuring = true;
    {
      const auto scan = first.Scan(path, cancelled, workspace);
      if (!scan || scan->Meta.TotalNotes != 1) return 1;
    }
    measuring = false;
    largeAllocationCount = 0;
    measuring = true;
    for (int i = 0; i < 4; ++i) {
      bms_parser::Parser parser;
      const auto scan = parser.Scan(path, cancelled, workspace);
      if (!scan || scan->Meta.TotalNotes != 1) return 1;
    }
    measuring = false;
    std::cout << "Workspace: repeated large allocations=" << largeAllocationCount << '\n';
    if (largeAllocationCount != 0) {
      std::cerr << "Warm worker must reuse input and decoded-text storage\n";
      return 1;
    }
    writeChart(4 * 1024 * 1024);
    measuring = true;
    {
      bms_parser::Parser parser;
      const auto scan = parser.Scan(path, cancelled, workspace);
      if (!scan || scan->Meta.TotalNotes != 1) return 1;
    }
    measuring = false;
    if (liveBytes > 4 * 1024 * 1024) {
      std::cerr << "An oversized chart must not leave unbounded worker storage\n";
      return 1;
    }
  }
  if (liveBytes != 0) return 1;
  return 0;
}

int testBmsonLayers() {
  for (bool scanOnly : {false, true}) {
    std::size_t smallerPeak = 0;
    for (int channels : {256, 512}) {
      std::string text = R"({"version":"1.0.0","info":{"init_bpm":120},"sound_channels":[)";
      for (int i = 0; i < channels; ++i) {
        if (i) text += ',';
        text += R"({"name":"a.wav","notes":[{"x":1,"y":0}]})";
      }
      text += "]}";
      const std::vector<unsigned char> bytes(text.begin(), text.end());
      std::atomic_bool cancelled{false};
      peakBytes = liveBytes;
      measuring = true;
      bool valid = false;
      {
        bms_parser::Parser parser;
        if (scanOnly) {
          const auto scan = parser.Scan(bytes, cancelled);
          valid = scan && scan->Meta.TotalNotes == 1 && scan->Meta.PlayLength == 0;
        } else {
          bms_parser::Chart *raw = nullptr;
          parser.Parse(bytes, &raw, false, false, cancelled);
          const std::unique_ptr<bms_parser::Chart> chart(raw);
          valid = chart && chart->Meta.TotalNotes == 1 && chart->Meta.PlayLength == 0 &&
              chart->WavSlices.size() == 1 && chart->WavSlices.begin()->second.size() == size_t(channels);
        }
      }
      measuring = false;
      std::cout << "Bmson " << (scanOnly ? "Scan" : "Full") << ": channels=" << channels
                << " input_bytes=" << bytes.size() << " peak_live_bytes=" << peakBytes << '\n';
      // Small generated inputs expose quadratic retained layer prefixes. Leave
      // room for standard-library node sizes while requiring linear growth.
      if (!valid || liveBytes != 0 || peakBytes > bytes.size() * 96 ||
          (smallerPeak && peakBytes > smallerPeak * 5 / 2 + 65536)) {
        std::cerr << "Layered bmson must retain linear heap and one scoring note\n";
        return 1;
      }
      smallerPeak = peakBytes;
    }
  }
  return 0;
}

int testModifierScratchReuse() {
  std::string text = "#BPM 120\n#00019:01\n#00111:";
  for (int note = 0; note < 4096; ++note) text += "01";
  text += '\n';
  std::atomic_bool cancelled{false};
  bms_parser::Parser parser;
  bms_parser::Chart *raw = nullptr;
  parser.Parse(std::vector<unsigned char>(text.begin(), text.end()), &raw,
               false, false, cancelled);
  const std::unique_ptr<bms_parser::Chart> chart(raw);
  if (!chart || chart->Meta.TotalNotes != 4097) return 1;
  bms_parser::MirrorModifier mirror;
  bms_parser::LaneAssignModifier assign("S7654321");
  const auto check = [&](bms_parser::BaseModifier &modifier) {
    allocationCount = 0;
    measuring = true;
    modifier.Modify(*chart);
    measuring = false;
    std::cout << modifier.Name() << ": 4097 notes, " << allocationCount
              << " allocations\n";
    return allocationCount < 128 && chart->Meta.TotalNotes == 4097;
  };
  const bool mirrored = check(mirror);
  const bool assigned = check(assign);
  return mirrored && assigned ? 0 : 1;
}

int main() {
  if (testModifierScratchReuse() != 0) return 1;
  if (testBmsonLayers() != 0) return 1;
  if (testWorkspaceReuse() != 0) return 1;
  std::string text = "#TITLE scan memory budget\n#BPM 150\n#WAV01 note.wav\n";
  for (int measure = 0; measure < 256; ++measure) {
    char channel[16];
    std::snprintf(channel, sizeof(channel), "#%03d11:", measure);
    text += channel;
    for (int note = 0; note < 1000; ++note) text += "01";
    text += '\n';
  }
  const std::vector<unsigned char> bytes(text.begin(), text.end());
  std::atomic_bool cancelled{false};
  for (bool metadataOnly : {false, true}) {
    peakBytes = liveBytes;
    allocationCount = 0;
    measuring = true;
    int notes = -1;
    {
      bms_parser::Parser parser;
      if (metadataOnly) {
        bms_parser::Chart *raw = nullptr;
        parser.Parse(bytes, &raw, false, true, cancelled);
        const std::unique_ptr<bms_parser::Chart> chart(raw);
        if (chart) notes = chart->Meta.TotalNotes;
      } else {
        const auto chart = parser.Scan(bytes, cancelled);
        if (chart) notes = chart->Meta.TotalNotes;
      }
    }
    measuring = false;
    std::cout << (metadataOnly ? "Metadata" : "Scan")
              << ": notes=" << notes << " peak_live_bytes=" << peakBytes
              << " allocations=" << allocationCount << '\n';
    // Per-note lane nodes must be recycled after old measures retire. This
    // catches returning to one general-heap allocation per scoring note.
    // Allow for libc++/libstdc++ differences in deque block allocation.
    if (notes != 256000 || peakBytes > 8 * 1024 * 1024 || liveBytes != 0 ||
        allocationCount > 256000 / 2) {
      std::cerr << "Expected 256000 notes, <=8 MiB peak live heap, <=0.5 allocations per note and no retained allocations\n";
      return 1;
    }
  }
  // Interrupt a dense measure. Derive the allocation trigger from a completed
  // parse so reducing allocation churn cannot silently bypass cancellation.
  // This avoids wall-clock deadlines and production-only test hooks.
  std::string denseText = "#BPM 150\n#00111:";
  for (int note = 0; note < 256000; ++note) denseText += "01";
  denseText += '\n';
  const std::vector<unsigned char> denseBytes(denseText.begin(), denseText.end());
  for (bool metadataOnly : {false, true}) {
    std::size_t completeAllocations = 0;
    for (bool interrupt : {false, true}) {
      allocationCount = 0;
      cancelAtAllocation = interrupt ? completeAllocations * 3 / 4 : 0;
      cancelled = false;
      cancelTarget = interrupt ? &cancelled : nullptr;
      measuring = true;
      int notes = -1;
      {
        bms_parser::Parser parser;
        if (metadataOnly) {
          bms_parser::Chart *raw = nullptr;
          parser.Parse(denseBytes, &raw, false, true, cancelled);
          const std::unique_ptr<bms_parser::Chart> chart(raw);
          if (chart) notes = chart->Meta.TotalNotes;
        } else {
          const auto chart = parser.Scan(denseBytes, cancelled);
          if (chart) notes = chart->Meta.TotalNotes;
        }
      }
      measuring = false;
      cancelTarget = nullptr;
      if (!interrupt) {
        completeAllocations = allocationCount;
        if (notes != 256000 || liveBytes != 0 || completeAllocations < 4) return 1;
        continue;
      }
      std::cout << (metadataOnly ? "Metadata" : "Scan")
                << ": cancelled=" << cancelled << " allocations_after_cancel="
                << (allocationCount > cancelAtAllocation ? allocationCount - cancelAtAllocation : 0)
                << '\n';
      if (!cancelled || notes != -1 || liveBytes != 0 ||
          allocationCount > cancelAtAllocation + 1024) {
        std::cerr << "Cancellation must stop allocation-heavy work without publishing a partial chart\n";
        return 1;
      }
    }
  }
  const auto checkFullCancellation = [&](const std::vector<unsigned char> &input,
                                         int expectedNotes,
                                         std::size_t cancelBeforeEnd) {
    std::size_t fullAllocations = 0;
    for (bool interrupt : {false, true}) {
      allocationCount = 0;
      cancelAtAllocation = interrupt ? fullAllocations - cancelBeforeEnd : 0;
      cancelled = false;
      cancelTarget = interrupt ? &cancelled : nullptr;
      measuring = true;
      int notes = -1;
      {
        bms_parser::Parser parser;
        bms_parser::Chart *raw = nullptr;
        parser.Parse(input, &raw, false, false, cancelled);
        const std::unique_ptr<bms_parser::Chart> chart(raw);
        if (chart) notes = chart->Meta.TotalNotes;
      }
      measuring = false;
      cancelTarget = nullptr;
      if (!interrupt) {
        fullAllocations = allocationCount;
        if (notes != expectedNotes || fullAllocations <= cancelBeforeEnd || liveBytes != 0)
          return false;
        continue;
      }
      std::cout << "Full: expected_notes=" << expectedNotes
                << " cancelled=" << cancelled << " allocations_after_cancel="
                << (allocationCount > cancelAtAllocation ? allocationCount - cancelAtAllocation : 0)
                << '\n';
      if (!cancelled || notes != -1 || liveBytes != 0 ||
          allocationCount > cancelAtAllocation + 1024) return false;
    }
    return true;
  };
  // Full parses allocate notes during publication; long holds also move their
  // interior normal notes to BGM when the eventual tail is decoded.
  std::string heldText = "#BPM 150\n#00051:01\n#00111:";
  for (int note = 0; note < 256000; ++note) heldText += "01";
  heldText += "\n#00251:01\n";
  const std::vector<unsigned char> heldBytes(heldText.begin(), heldText.end());
  const bool publicationCancelled = checkFullCancellation(denseBytes, 256000, 128000);
  const bool holdCloseCancelled = checkFullCancellation(heldBytes, 1, 256000);
  if (!publicationCancelled || !holdCloseCancelled) {
    std::cerr << "Cancellation must stop full-parse note publication and hold closure\n";
    return 1;
  }
}
