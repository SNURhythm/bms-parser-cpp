#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#if WITH_AMALGAMATION
#include "bms_parser.hpp"
#else
#include "../src/Chart.h"
#include "../src/LongNote.h"
#include "../src/Modifier.h"
#include "../src/Parser.h"
#include "../src/ParserScratch.h"
#include "../src/SHA256.h"
#include "../src/md5.h"

#endif

namespace {
std::atomic_bool *cancelOnAllocationTarget = nullptr;
size_t cancelOnAllocationSize = 0;
} // namespace

void *operator new(std::size_t size) {
  if (cancelOnAllocationTarget != nullptr &&
      size == cancelOnAllocationSize) {
    cancelOnAllocationTarget->store(true);
    cancelOnAllocationTarget = nullptr;
  }
  if (void *memory = std::malloc(size)) {
    return memory;
  }
  throw std::bad_alloc();
}

void operator delete(void *memory) noexcept { std::free(memory); }

void operator delete(void *memory, std::size_t) noexcept { std::free(memory); }

#define ASSERT_EQ(a, b, desc)                                                  \
  if ((a) != (b)) {                                                                \
    std::cerr << desc << std::endl;                                            \
    std::cerr << "\tExpected: " << (a) << std::endl;                             \
    std::cerr << "\tActual: " << (b) << std::endl;                               \
    return 1;                                                                  \
  } else {                                                                     \
    std::cout << "\t" << desc << " passed" << std::endl;                       \
  }
#define ASSERT_EQW(a, b, desc)                                                 \
  if ((a) != (b)) {                                                                \
    std::cerr << desc;                                                         \
    std::wcerr << "\tExpected: " << (a) << std::endl;                            \
    std::wcerr << "\tActual: " << (b) << std::endl;                              \
    return 1;                                                                  \
  } else {                                                                     \
    std::cout << "\t" << desc << " passed" << std::endl;                       \
  }
std::string ws2s(const std::wstring &wstr) {
  return std::string().assign(wstr.begin(), wstr.end());
}

std::string noteLanesByTimeline(const bms_parser::Chart *chart) {
  std::ostringstream output;
  bool isFirstTimeline = true;
  for (const auto *measure : chart->Measures) {
    for (const auto *timeline : measure->TimeLines) {
      std::ostringstream lanes;
      bool isFirstLane = true;
      for (size_t i = 0; i < timeline->Notes.size(); ++i) {
        if (timeline->Notes[i] == nullptr) {
          continue;
        }
        if (!isFirstLane) {
          lanes << "+";
        }
        lanes << i;
        isFirstLane = false;
      }
      const auto laneText = lanes.str();
      if (laneText.empty()) {
        continue;
      }
      if (!isFirstTimeline) {
        output << ";";
      }
      output << laneText;
      isFirstTimeline = false;
    }
  }
  return output.str();
}

std::string joinLaneIndices(const std::vector<int> &lanes) {
  std::ostringstream output;
  for (size_t i = 0; i < lanes.size(); ++i) {
    if (i > 0) {
      output << ",";
    }
    output << lanes[i];
  }
  return output.str();
}

std::vector<bms_parser::LongNote *> longNoteHeads(
    const bms_parser::Chart *chart) {
  std::vector<bms_parser::LongNote *> heads;
  for (const auto *measure : chart->Measures) {
    for (const auto *timeline : measure->TimeLines) {
      for (auto *note : timeline->Notes) {
        auto *longNote = dynamic_cast<bms_parser::LongNote *>(note);
        if (longNote != nullptr && !longNote->IsTail()) {
          heads.push_back(longNote);
        }
      }
    }
  }
  return heads;
}

std::unique_ptr<bms_parser::Chart> makeModifierTestChart(bool includeScratch) {
  auto chart = std::make_unique<bms_parser::Chart>();
  chart->Meta.KeyMode = 7;
  chart->Meta.IsDP = false;

  auto *measure = new bms_parser::Measure();
  const int laneEnd = includeScratch ? 8 : 7;
  for (int lane = 0; lane < laneEnd; ++lane) {
    auto *timeline = new bms_parser::TimeLine(16, false);
    timeline->Timing = lane * 1000000LL;
    timeline->BeatPosition = static_cast<double>(lane) / laneEnd;
    timeline->SetNote(lane, new bms_parser::Note(lane + 1));
    measure->TimeLines.push_back(timeline);
  }
  chart->Measures.push_back(measure);
  bms_parser::BaseModifier::RecalculateNoteCounts(*chart);
  return chart;
}

std::unique_ptr<bms_parser::Chart> makeDpModifierTestChart() {
  auto chart = std::make_unique<bms_parser::Chart>();
  chart->Meta.KeyMode = 14;
  chart->Meta.IsDP = true;

  auto *measure = new bms_parser::Measure();
  for (int lane = 0; lane < 16; ++lane) {
    auto *timeline = new bms_parser::TimeLine(16, false);
    timeline->Timing = lane * 1000000LL;
    timeline->BeatPosition = static_cast<double>(lane) / 16.0;
    timeline->SetNote(lane, new bms_parser::Note(lane + 1));
    measure->TimeLines.push_back(timeline);
  }
  chart->Measures.push_back(measure);
  bms_parser::BaseModifier::RecalculateNoteCounts(*chart);
  return chart;
}

std::vector<unsigned char> bytesFromString(const std::string &content) {
  return std::vector<unsigned char>(content.begin(), content.end());
}

bool hasReferencedWav(const bms_parser::Chart *chart, int wav) {
  return chart->ReferencedWavTable.find(wav) !=
         chart->ReferencedWavTable.end();
}

bool hasReferencedBmp(const bms_parser::Chart *chart, int bmp) {
  return chart->ReferencedBmpTable.find(bmp) !=
         chart->ReferencedBmpTable.end();
}

int runEncodingTests() {
  for (const auto &entry : std::vector<std::pair<std::string, std::string>>{
           {"#CHARSET SHIFT_JIS\r\n#TITLE \x83\x65\x83\x58\x83\x67\r\n", u8"#CHARSET SHIFT_JIS\r\n#TITLE テスト\r\n"},
           {"#CHARSET EUC-KR\n#TITLE \xc7\xd1\xb1\xb9\xbe\xee\n", u8"#CHARSET EUC-KR\n#TITLE 한국어\n"},
           {u8"#CHARSET UTF-8\n#TITLE 한국어\n", u8"#CHARSET UTF-8\n#TITLE 한국어\n"},
           {"", ""}}) {
    ASSERT_EQ(entry.second, bms_parser::Parser::DecodeText(bytesFromString(entry.first)),
              "source_text_uses_chart_decoder_and_preserves_line_endings");
  }

  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::string content = std::string("#TITLE ") + koreanTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_utf8_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::string content = std::string("#CHARSET UTF-8\n#TITLE ") +
                                koreanTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_declared_utf8_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::string content =
        std::string("\xef\xbb\xbf\n#TITLE ") + koreanTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_utf8_bom_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::vector<unsigned char> content = {
        0xff, 0xfe, 0x0a, 0x00, 0x23, 0x00, 0x54, 0x00, 0x49, 0x00, 0x54,
        0x00, 0x4c, 0x00, 0x45, 0x00, 0x20, 0x00, 0x5c, 0xd5,
        0x6d, 0xad, 0xb4, 0xc5, 0x0a, 0x00,
        0x23, 0, 0x42, 0, 0x50, 0, 0x4d, 0, 0x20, 0, 0x31, 0, 0x32, 0, 0x30, 0, 0x0a, 0,
    };
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(content, &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_utf16le_bom_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::vector<unsigned char> content = {
        0xfe, 0xff, 0x00, 0x0a, 0x00, 0x23, 0x00, 0x54, 0x00, 0x49, 0x00,
        0x54, 0x00, 0x4c, 0x00, 0x45, 0x00, 0x20, 0xd5, 0x5c,
        0xad, 0x6d, 0xc5, 0xb4, 0x00, 0x0a,
        0, 0x23, 0, 0x42, 0, 0x50, 0, 0x4d, 0, 0x20, 0, 0x31, 0, 0x32, 0, 0x30, 0, 0x0a,
    };
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(content, &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_utf16be_bom_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::string eucKrTitle = "\xc7\xd1\xb1\xb9\xbe\xee";
    const std::string content = std::string("#TITLE ") + eucKrTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_euckr_heuristic_korean_title: ");
    delete chart;
  }
  {
    const std::string koreanTitle =
        "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
    const std::string eucKrTitle = "\xc7\xd1\xb1\xb9\xbe\xee";
    const std::string content =
        std::string("#CHARSET EUC-KR\n#TITLE ") + eucKrTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(koreanTitle, chart->Meta.Title,
              "parser_encoding_declared_euckr_korean_title: ");
    delete chart;
  }
  {
    const std::string shiftJisTitle = "\x83\x65\x83\x58\x83\x67";
    const std::string utf8Title =
        "\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88";
    const std::string content = std::string("#TITLE ") + shiftJisTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(utf8Title, chart->Meta.Title,
              "parser_encoding_shiftjis_heuristic_title: ");
    delete chart;
  }
  {
    const std::string shiftJisTitle = "\x83\x65\x83\x58\x83\x67";
    const std::string utf8Title =
        "\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88";
    const std::string content = std::string("#CHARSET SHIFT_JIS\n#TITLE ") +
                                shiftJisTitle + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content + "\n#BPM 120\n"), &chart, false, false, cancel);

    ASSERT_EQ(utf8Title, chart->Meta.Title,
              "parser_encoding_declared_shiftjis_title: ");
    delete chart;
  }
  return 0;
}

// These cases pin Java detection order/sampling and explicit charset extensions.
int runEncodingPreservationTests() {
  const std::string sjis = "\x83\x65\x83\x58\x83\x67";
  const std::string japanese = "\xe3\x83\x86\xe3\x82\xb9\xe3\x83\x88";
  const std::string korean = "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4";
  const std::string eucKr = "\xc7\xd1\xb1\xb9\xbe\xee";
  const std::string padding = "*" + std::string(131072, 'x') + "\n";
  struct Case { const char *name; std::string input; std::string title; };
  const std::vector<Case> cases = {
      {"late_declaration", "#TITLE " + eucKr + "\n" + padding +
           "#eNcOdInG\t'KS_X_1001'", korean},
      {"late_non_ascii", padding + "#TITLE " + sjis, japanese},
      {"java_detection_samples_first_64k", "#TITLE \xa1\xa1\n" + padding +
           "*\x83\x65\x83\x58\x83\x67\n", "\xe3\x80\x80"},
      {"java_rejects_non_roundtripping_euckr", "#TITLE \xa1\xa1\n*\x83\x65\n",
           "\xef\xbd\xa1\xef\xbd\xa1"},
      {"java_rejects_unmapped_euckr", "#TITLE \xa1\xa1\n*\x81\xa1\xa1\n",
           "\xef\xbd\xa1\xef\xbd\xa1"},
      {"first_declaration_wins", "#CHARSET SHIFT_JIS\r\n#CHARSET EUC-KR\n#TITLE " + sjis, japanese},
      {"empty_first_declaration", "#CHARSET\r\n#ENCODING EUC-KR\n#TITLE " + sjis, japanese},
      {"embedded_declaration_ignored", "*#CHARSET EUC-KR\n#TITLE " + sjis, japanese},
      {"header_suffix_ignored", "#CHARSETX EUC-KR\n#TITLE " + sjis, japanese},
      {"utf8_bom_overrides_declaration", "\xef\xbb\xbf#CHARSET SHIFT_JIS\n#TITLE " + korean, korean},
      {"utf8_declaration_replaces_invalid_bytes", "#CHARSET UTF8\n#TITLE " + sjis, u8"�e�X�g"},
      {"utf8_selected_after_legacy_roundtrip_failure", "#TITLE " + korean, korean},
      {"invalid_utf8_overlong_falls_back", "#TITLE \xc0\xaf", "\xec\x9c\xa0"},
      {"shiftjis_ascii_exceptions_and_trail", "#CHARSET SHIFT_JIS\n#TITLE A\\~\x83\x5c-Z",
           "A\xc2\xa5\xe2\x80\xbe\xe3\x82\xbd-Z"},
      {"shiftjis_del_mapping", "#CHARSET SHIFT_JIS\n#TITLE A\x7f-Z", "A -Z"},
      {"empty_input", "", ""},
  };
  for (const auto &entry : cases) {
    for (bool metaOnly : {false, true}) {
      bms_parser::Parser parser;
      std::atomic_bool cancel = false;
      bms_parser::Chart *raw = nullptr;
      parser.Parse(bytesFromString(entry.input + "\n#BPM 120\n"), &raw, false, metaOnly, cancel);
      std::unique_ptr<bms_parser::Chart> chart(raw);
      ASSERT_EQ(entry.title, chart->Meta.Title, entry.name);
    }
  }
  // Move non-ASCII text and special ASCII mappings across word boundaries.
  for (size_t prefix = 0; prefix < 32; ++prefix) {
    const std::string ascii(prefix, 'a');
    const std::string input = "#CHARSET SHIFT_JIS\n#TITLE " + ascii + sjis + "\\~";
    bms_parser::Parser parser;
    std::atomic_bool cancel = false;
    bms_parser::Chart *raw = nullptr;
    parser.Parse(bytesFromString(input + "\n#BPM 120\n"), &raw, false, false, cancel);
    std::unique_ptr<bms_parser::Chart> chart(raw);
    const std::string expected = ascii + japanese + "\xc2\xa5\xe2\x80\xbe";
    ASSERT_EQ(expected, chart->Meta.Title, "encoding_word_boundary");
  }
  return 0;
}

int runReferencedWavTests() {
  const std::string content =
      "#BPM 120\n"
      "#WAV01 bgm.wav\n"
      "#WAV02 key.wav\n"
      "#WAV03 invisible.wav\n"
      "#WAV04 unused.wav\n"
      "#BMP00 default-poor.png\n"
      "#BMP01 base.png\n"
      "#BMP02 layer.png\n"
      "#BMP03 unused.png\n"
      "#00101:01\n"
      "#00111:02\n"
      "#00131:03\n"
      "#00104:01\n"
      "#00107:02\n";
  bms_parser::Chart *chart = nullptr;
  std::atomic_bool cancel = false;
  bms_parser::Parser parser;
  parser.Parse(bytesFromString(content), &chart, false, false, cancel);

  ASSERT_EQ(true, hasReferencedWav(chart, 1), "referenced_wav_background: ");
  ASSERT_EQ(true, hasReferencedWav(chart, 2), "referenced_wav_playable: ");
  ASSERT_EQ(true, hasReferencedWav(chart, 3), "referenced_wav_invisible: ");
  ASSERT_EQ(false, hasReferencedWav(chart, 4),
            "referenced_wav_unused: ");
  ASSERT_EQ(std::string("bgm.wav"), chart->ReferencedWavTable[1],
            "referenced_wav_background_path: ");
  ASSERT_EQ(std::string("key.wav"), chart->ReferencedWavTable[2],
            "referenced_wav_playable_path: ");
  ASSERT_EQ(std::string("invisible.wav"), chart->ReferencedWavTable[3],
            "referenced_wav_invisible_path: ");
  ASSERT_EQ(static_cast<size_t>(3), chart->ReferencedWavTable.size(),
            "referenced_wav_count: ");
  ASSERT_EQ(true, hasReferencedBmp(chart, 0), "referenced_bmp_default: ");
  ASSERT_EQ(true, hasReferencedBmp(chart, 1), "referenced_bmp_base: ");
  ASSERT_EQ(true, hasReferencedBmp(chart, 2), "referenced_bmp_layer: ");
  ASSERT_EQ(false, hasReferencedBmp(chart, 3), "referenced_bmp_unused: ");
  ASSERT_EQ(std::string("default-poor.png"), chart->ReferencedBmpTable[0],
            "referenced_bmp_default_path: ");
  ASSERT_EQ(std::string("base.png"), chart->ReferencedBmpTable[1],
            "referenced_bmp_base_path: ");
  ASSERT_EQ(std::string("layer.png"), chart->ReferencedBmpTable[2],
            "referenced_bmp_layer_path: ");
  ASSERT_EQ(static_cast<size_t>(3), chart->ReferencedBmpTable.size(),
            "referenced_bmp_count: ");
  delete chart;
  return 0;
}

int runBgaPoorSequenceTests() {
  const auto parse = [](const std::string &content) {
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    return chart;
  };
  const auto sequenceAt = [](const bms_parser::Chart *chart,
                             std::size_t measureIndex)
      -> const bms_parser::BgaPoorSequence * {
    if (chart == nullptr || measureIndex >= chart->Measures.size()) {
      return nullptr;
    }
    const auto *measure = chart->Measures[measureIndex];
    if (measure == nullptr || measure->TimeLines.size() != 1) {
      return nullptr;
    }
    const auto *timeline = measure->TimeLines.front();
    if (timeline == nullptr || !timeline->BgaPoor.has_value()) {
      return nullptr;
    }
    return &*timeline->BgaPoor;
  };

  {
    const auto *chart =
        parse("#BPM 120\n#BMP01 one.png\n#BMP02 two.png\n#00106:01000200\n");
    const auto *sequence = sequenceAt(chart, 1);
    ASSERT_EQ(true, (sequence != nullptr),
              "bga_poor_sequence_without_bmp00_exists: ");
    if (sequence == nullptr) {
      delete chart;
      return 1;
    }
    const std::vector<int> expected = {1, bms_parser::BgaSequenceBlank, 2,
                                       bms_parser::BgaSequenceBlank};
    ASSERT_EQ(true, (sequence->Frames == expected),
              "bga_poor_sequence_without_bmp00_preserves_cells: ");
    ASSERT_EQ(static_cast<size_t>(1), chart->Measures[1]->TimeLines.size(),
              "bga_poor_sequence_has_no_fractional_timelines: ");
    ASSERT_EQ(0LL, chart->Meta.PlayLength,
              "bga_poor_sequence_does_not_extend_play_length: ");
    delete chart;
  }
  {
    const auto *chart = parse("#BPM 120\n#BMP00 default.png\n#BMP01 one.png\n#BMP02 two.png\n"
                              "#00106:01000200\n");
    const auto *sequence = sequenceAt(chart, 1);
    ASSERT_EQ(true, (sequence != nullptr),
              "bga_poor_sequence_with_bmp00_exists: ");
    if (sequence == nullptr) {
      delete chart;
      return 1;
    }
    const std::vector<int> expected = {1, 0, 2,
                                       0};
    ASSERT_EQ(true, (sequence->Frames == expected),
              "bga_poor_sequence_zero_uses_bmp00_like_java: ");
    delete chart;
  }
  {
    const auto *chart = parse("#BPM 120\n#BMP00 default.png\n#BMP01 one.png\n#BMP02 two.png\n"
                              "#BMP03 three.png\n#00106:01000100\n"
                              "#00106:02000300\n");
    const auto *sequence = sequenceAt(chart, 1);
    ASSERT_EQ(true, (sequence != nullptr),
              "bga_poor_sequence_last_row_exists: ");
    if (sequence == nullptr) {
      delete chart;
      return 1;
    }
    const std::vector<int> expected = {2, 0, 3,
                                       0};
    ASSERT_EQ(true, (sequence->Frames == expected),
              "bga_poor_sequence_last_active_row_wins: ");
    delete chart;
  }
  {
    const auto *chart = parse("#BPM 120\n#BMP01 one.png\n#BMP02 two.png\n"
                              "#00106:01000100\n#00206:02000200\n");
    const auto *first = sequenceAt(chart, 1);
    const auto *second = sequenceAt(chart, 2);
    ASSERT_EQ(true, (first != nullptr && second != nullptr),
              "bga_poor_sequence_successive_measures_exist: ");
    if (first == nullptr || second == nullptr) {
      delete chart;
      return 1;
    }
    const std::vector<int> firstExpected = {1};
    const std::vector<int> secondExpected = {2};
    ASSERT_EQ(true, (first->Frames == firstExpected &&
                     second->Frames == secondExpected),
              "bga_poor_sequence_successive_measures_stay_separate: ");
    delete chart;
  }
  {
    const auto *chart = parse("#BPM 120\n#BMP01 one.png\n#00106:0102\n");
    const auto *sequence = sequenceAt(chart, 1);
    ASSERT_EQ(true, (sequence != nullptr),
              "bga_poor_sequence_unresolved_cell_exists: ");
    if (sequence == nullptr) {
      delete chart;
      return 1;
    }
    const std::vector<int> expected = {1, bms_parser::BgaSequenceBlank};
    ASSERT_EQ(true, (sequence->Frames == expected),
              "bga_poor_sequence_unresolved_nonzero_is_blank: ");
    ASSERT_EQ(static_cast<size_t>(1), chart->ReferencedBmpTable.size(),
              "bga_poor_sequence_unresolved_nonzero_is_not_registered: ");
    ASSERT_EQ(true, (hasReferencedBmp(chart, 1)),
              "bga_poor_sequence_defined_nonzero_is_registered: ");
    delete chart;
  }
  {
    constexpr size_t cellCount = 1'000'123;
    std::string cells;
    cells.reserve(cellCount * 2);
    for (size_t index = 0; index < cellCount; ++index) {
      cells += "01";
    }
    const std::string content =
        "#BPM 120\n#BMP01 one.png\n#00001:01\n#00106:" + cells + "\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    cancelOnAllocationTarget = &cancel;
    cancelOnAllocationSize = cellCount * sizeof(int);
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    cancelOnAllocationTarget = nullptr;
    cancelOnAllocationSize = 0;
    std::unique_ptr<bms_parser::Chart> ownedChart(chart);
    bool publishedPoorSequence = false;
    if (chart != nullptr) {
      for (const auto *measure : chart->Measures) {
        for (const auto *timeline : measure->TimeLines) {
          publishedPoorSequence =
              publishedPoorSequence || timeline->BgaPoor.has_value();
        }
      }
    }
    ASSERT_EQ(true, (cancel && chart == nullptr && !publishedPoorSequence),
              "bga_poor_sequence_cancellation_discards_partial_sequence: ");
  }
  return 0;
}

int runParserRandomTests() {
  {
    const std::string content =
        "#TITLE base\n"
        "#RANDOM 2\n"
        "#IF 1\n"
        "#RANDOM 3\n"
        "#ENDRANDOM\n"
        "#TITLE one\n"
        "#ENDIF\n"
        "#IF 2\n"
        "#TITLE two\n"
        "#RANDOM 3\n"
        "#IF 1\n"
        "#ARTIST nested-one\n"
        "#ENDIF\n"
        "#IF 3\n"
        "#ARTIST nested-three\n"
        "#ENDIF\n"
        "#ENDRANDOM\n"
        "#ENDIF\n"
        "#ENDRANDOM\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.SetRandomValues({2, 1, 3});
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);

    ASSERT_EQ(std::string("two"), chart->Meta.Title,
              "parser_random_selected_title: ");
    ASSERT_EQ(std::string("nested-three"), chart->Meta.Artist,
              "parser_random_selected_nested_artist: ");
    ASSERT_EQ(std::string("2,1,3"), joinLaneIndices(chart->Meta.RandomValues),
              "parser_random_selected_values: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE base\n"
        "#RANDOM 2\n"
        "#IF 1\n"
        "#RANDOM 2\n"
        "#IF 1\n"
        "#TITLE leaked\n"
        "#ENDIF\n"
        "#ENDRANDOM\n"
        "#ENDIF\n"
        "#IF 2\n"
        "#TITLE active\n"
        "#ENDIF\n"
        "#ENDRANDOM\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.SetRandomValues({2, 1});
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);

    ASSERT_EQ(std::string("active"), chart->Meta.Title,
              "parser_random_inactive_nested_branch_not_parsed: ");
    ASSERT_EQ(std::string("2,1"), joinLaneIndices(chart->Meta.RandomValues),
              "parser_random_nested_values_consumed_like_java: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE base\n"
        "#RANDOM 3\n"
        "#IF 1\n"
        "#TITLE one\n"
        "#ELSEIF 2\n"
        "#TITLE two\n"
        "#ELSE\n"
        "#TITLE fallback\n"
        "#ENDIF\n"
        "#ENDRANDOM\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.SetRandomValues({3});
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);

    ASSERT_EQ(std::string("base"), chart->Meta.Title,
              "parser_random_java_ignores_else_directives: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE base\n"
        "#RANDOM 2\n"
        "#IF 1\n"
        "#TITLE first\n"
        "#ENDIF\n"
        "#RANDOM 2\n"
        "#IF 2\n"
        "#ARTIST second\n"
        "#ENDIF\n"
        "#ENDRANDOM\n"
        "#IF 2\n"
        "#GENRE after\n"
        "#ENDIF\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.SetRandomValues({1, 2});
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);

    ASSERT_EQ(std::string("first"), chart->Meta.Title,
              "parser_random_implicit_sibling_first: ");
    ASSERT_EQ(std::string("second"), chart->Meta.Artist,
              "parser_random_implicit_sibling_second: ");
    ASSERT_EQ(std::string(""), chart->Meta.Genre,
              "parser_random_java_keeps_parent: ");
    ASSERT_EQ(std::string("1,2"), joinLaneIndices(chart->Meta.RandomValues),
              "parser_random_implicit_sibling_values: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE base\n"
        "#RANDOM 2\n"
        "#IF 1\n"
        "#TITLE one\n"
        "#ENDIF\n"
        "#IF 2\n"
        "#TITLE two\n"
        "#ENDIF\n"
        "#ENDRANDOM\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.SetRandomSeed(12345);
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);

    const auto randomValues = joinLaneIndices(chart->Meta.RandomValues);
    const bool randomValueInRange = randomValues == "1" || randomValues == "2";
    ASSERT_EQ(true, randomValueInRange,
              "parser_random_generated_value_range: ");
    delete chart;
  }
  return 0;
}

int runModifierTests() {
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::MirrorModifier modifier;
    modifier.Modify(*chart);
    ASSERT_EQ("6;5;4;3;2;1;0", noteLanesByTimeline(chart.get()),
              "mirror_modifier_lanes: ");
    ASSERT_EQ("7,6,5,4,3,2,1,0",
              joinLaneIndices(modifier.GetLaneOrder(chart->Meta)),
              "mirror_modifier_lane_order: ");
  }
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::RandomModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("5;2;4;6;1;0;3", noteLanesByTimeline(chart.get()),
              "random_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::RRandomModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("4;3;2;1;0;6;5", noteLanesByTimeline(chart.get()),
              "r_random_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    bms_parser::RandomExModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("6;5;0;1;7;2;3;4", noteLanesByTimeline(chart.get()),
              "random_ex_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    bms_parser::LaneAssignModifier modifier("S1234567");
    modifier.Modify(*chart);
    ASSERT_EQ("0;1;2;3;4;5;6;7", noteLanesByTimeline(chart.get()),
              "lane_assign_modifier_identity_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    bms_parser::LaneAssignModifier modifier("1234567S");
    modifier.Modify(*chart);
    ASSERT_EQ("7;0;1;2;3;4;5;6", noteLanesByTimeline(chart.get()),
              "lane_assign_modifier_rotated_scratch_lanes: ");
    ASSERT_EQ("0,1,2,3,4,5,6,7",
              joinLaneIndices(modifier.GetLaneOrder(chart->Meta)),
              "lane_assign_modifier_rotated_scratch_order: ");
  }
  {
    auto chart = makeDpModifierTestChart();
    bms_parser::LaneAssignModifier modifier("L123456789ABCDER");
    modifier.Modify(*chart);
    ASSERT_EQ("0;1;2;3;4;5;6;7;8;9;10;11;12;13;14;15",
              noteLanesByTimeline(chart.get()),
              "lane_assign_modifier_dp_identity_lanes: ");
  }
  {
    auto chart = makeDpModifierTestChart();
    bms_parser::LaneAssignModifier modifier("R123456789ABCDEL");
    modifier.Modify(*chart);
    ASSERT_EQ("0;1;2;3;4;5;6;15;8;9;10;11;12;13;14;7",
              noteLanesByTimeline(chart.get()),
              "lane_assign_modifier_dp_scratch_swap_lanes: ");
    ASSERT_EQ("15,0,1,2,3,4,5,6,8,9,10,11,12,13,14,7",
              joinLaneIndices(modifier.GetLaneOrder(chart->Meta)),
              "lane_assign_modifier_dp_scratch_swap_order: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    std::string error;
    ASSERT_EQ(false,
              bms_parser::ValidateLaneAssignNotation(chart->Meta, "S1234566",
                                                     &error),
              "lane_assign_validation_duplicate: ");
    ASSERT_EQ(std::string("Duplicate lane symbol: 6"), error,
              "lane_assign_validation_duplicate_error: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    std::string error;
    ASSERT_EQ(false,
              bms_parser::ValidateLaneAssignNotation(chart->Meta, "S123456",
                                                     &error),
              "lane_assign_validation_missing_lane: ");
    ASSERT_EQ(std::string("Expected 8 lane symbols."), error,
              "lane_assign_validation_missing_lane_error: ");
  }
  {
    auto chart = makeDpModifierTestChart();
    std::string error;
    ASSERT_EQ(false,
              bms_parser::ValidateLaneAssignNotation(
                  chart->Meta, "L123456789ABCDEE", &error),
              "lane_assign_validation_dp_duplicate: ");
    ASSERT_EQ(std::string("Duplicate lane symbol: E"), error,
              "lane_assign_validation_dp_duplicate_error: ");
  }
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::SRandomModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("5;4;0;1;4;6;5", noteLanesByTimeline(chart.get()),
              "s_random_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::SpiralModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("2;5;1;4;0;3;6", noteLanesByTimeline(chart.get()),
              "spiral_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(false);
    bms_parser::HRandomModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("5;4;0;1;4;6;5", noteLanesByTimeline(chart.get()),
              "h_random_modifier_lanes: ");
  }
  {
    auto chart = makeModifierTestChart(true);
    bms_parser::AllScratchModifier modifier(12345);
    modifier.Modify(*chart);
    ASSERT_EQ("7;7;7;7;7;7;7;7", noteLanesByTimeline(chart.get()),
              "all_scr_modifier_lanes: ");
  }
  {
    auto modifier = bms_parser::CreatePlayOptionModifier("S-RANDOM-EX", 12345);
    const bool modifierCreated = modifier != nullptr;
    ASSERT_EQ(true, modifierCreated, "modifier_factory_s_random_ex: ");
    ASSERT_EQ(std::string("S-RANDOM-EX"), std::string(modifier->Name()),
              "modifier_factory_name: ");
    auto chart = makeModifierTestChart(true);
    modifier->Modify(*chart);
    ASSERT_EQ("2;1;1;6;7;0;5;3", noteLanesByTimeline(chart.get()),
              "s_random_ex_modifier_lanes: ");
  }
  {
    auto modifier = bms_parser::CreatePlayOptionModifier("NORMAL");
    const bool modifierCreated = modifier != nullptr;
    ASSERT_EQ(true, modifierCreated, "modifier_factory_normal: ");
    auto chart = makeModifierTestChart(true);
    modifier->Modify(*chart);
    ASSERT_EQ("7,0,1,2,3,4,5,6",
              joinLaneIndices(modifier->GetLaneOrder(chart->Meta)),
              "modifier_factory_normal_lane_order: ");
  }
  {
    auto modifier =
        bms_parser::CreatePlayOptionModifier("ASSIGN:1234567S", 12345);
    const bool modifierCreated = modifier != nullptr;
    ASSERT_EQ(true, modifierCreated, "modifier_factory_lane_assign: ");
    ASSERT_EQ(std::string("ASSIGN:1234567S"), std::string(modifier->Name()),
              "modifier_factory_lane_assign_name: ");
    auto chart = makeModifierTestChart(true);
    modifier->Modify(*chart);
    ASSERT_EQ("7;0;1;2;3;4;5;6", noteLanesByTimeline(chart.get()),
              "modifier_factory_lane_assign_lanes: ");
  }
  {
    auto modifier =
        bms_parser::CreatePlayOptionModifier("L123456789ABCDER", 12345);
    const bool modifierCreated = modifier != nullptr;
    ASSERT_EQ(true, modifierCreated, "modifier_factory_dp_lane_assign: ");
    ASSERT_EQ(std::string("ASSIGN:L123456789ABCDER"),
              std::string(modifier->Name()),
              "modifier_factory_dp_lane_assign_name: ");
    auto chart = makeDpModifierTestChart();
    modifier->Modify(*chart);
    ASSERT_EQ("0;1;2;3;4;5;6;7;8;9;10;11;12;13;14;15",
              noteLanesByTimeline(chart.get()),
              "modifier_factory_dp_lane_assign_lanes: ");
  }
  return 0;
}

int runLongNoteTypeTests() {
  {
    const std::string content =
      "#BPM 120\n"
        "#TITLE undefined-ln\n"
        "#WAV01 a.wav\n"
        "#WAV02 b.wav\n"
        "#00151:0102\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    auto heads = longNoteHeads(chart);
    ASSERT_EQ(static_cast<size_t>(1), heads.size(),
              "long_note_type_undefined_count: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::Undefined),
              static_cast<int>(heads[0]->Type),
              "long_note_type_undefined_head: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::Undefined),
              static_cast<int>(heads[0]->Tail->Type),
              "long_note_type_undefined_tail: ");
    delete chart;
  }
  {
    const std::string content =
      "#BPM 120\n"
        "#TITLE lnmode-hcn\n"
        "#LNMODE 3\n"
        "#WAV01 a.wav\n"
        "#WAV02 b.wav\n"
        "#00151:0102\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    auto heads = longNoteHeads(chart);
    ASSERT_EQ(static_cast<size_t>(1), heads.size(),
              "long_note_type_hcn_count: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::HellChargeNote),
              static_cast<int>(heads[0]->Type),
              "long_note_type_hcn_head: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::HellChargeNote),
              static_cast<int>(heads[0]->Tail->Type),
              "long_note_type_hcn_tail: ");
    delete chart;
  }
  {
    const std::string content =
      "#BPM 120\n"
        "#TITLE lnobj\n"
        "#LNOBJ 02\n"
        "#WAV01 a.wav\n"
        "#WAV02 b.wav\n"
        "#00111:0102\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    auto heads = longNoteHeads(chart);
    ASSERT_EQ(static_cast<size_t>(1), heads.size(),
              "long_note_type_lnobj_count: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::Undefined),
              static_cast<int>(heads[0]->Type),
              "long_note_type_lnobj_head: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::Undefined),
              static_cast<int>(heads[0]->Tail->Type),
              "long_note_type_lnobj_tail: ");
    delete chart;
  }
  {
    const std::string content =
      "#BPM 120\n"
        "#TITLE lnmode-hcn-lnobj\n"
        "#LNMODE 3\n"
        "#LNOBJ 02\n"
        "#WAV01 a.wav\n"
        "#WAV02 b.wav\n"
        "#00111:0102\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    auto heads = longNoteHeads(chart);
    ASSERT_EQ(static_cast<size_t>(1), heads.size(),
              "long_note_type_lnobj_hcn_count: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::HellChargeNote),
              static_cast<int>(heads[0]->Type),
              "long_note_type_lnobj_hcn_head: ");
    ASSERT_EQ(static_cast<int>(bms_parser::LongNoteType::HellChargeNote),
              static_cast<int>(heads[0]->Tail->Type),
              "long_note_type_lnobj_hcn_tail: ");
    delete chart;
  }
  return 0;
}

int runJudgeRankHeaderTests() {
  const std::vector<std::pair<std::string, int>> cases{
      {"", 2}, {"#RANK 0\n", 0}, {"#RANK 4\n", 4},
      {"#RANK +1\n", 1}, {"#RANK 9\n", 2},
      {"#RANK 1.5\n", 2}, {"#RANK garbage\n", 2},
      {"#RANK 1\n#RANK -1\n", 1},
      {"#DEFEXRANK 150\n", 150},
      {"#DEFEXRANK 150\n#RANK 0\n", 0},
      {"#RANK 0\n#DEFEXRANK 150\n", 150},
      {"#DEFEXRANK 150\n#RANK 5\n", 150},
      {"#DEFEXRANK 150\n#DEFEXRANK 0\n", 150},
      {"#DEFEXRANK 150\n#DEFEXRANK 2147483648\n", 150},
      {"#DEFEXRANK 150\n#DEFEXRANK 25tail\n", 150}};
  for (bool metaOnly : {false, true}) {
    for (const auto &entry : cases) {
      bms_parser::Chart *chart = nullptr;
      std::atomic_bool cancel = false;
      bms_parser::Parser parser;
      parser.Parse(bytesFromString("#BPM 120\n" + entry.first), &chart, false, metaOnly, cancel);
      ASSERT_EQ(entry.second, chart->Meta.Rank, "judge_rank_header: " + entry.first);
      ASSERT_EQ((entry.second > 4),
                (chart->Meta.RankType == bms_parser::JudgeRankType::DefExRank),
                "judge_rank_header_type: " + entry.first);
      delete chart;
    }
  }
  return 0;
}

int runChartProvenanceTests() {
  const auto parse = [](const std::string &content) {
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString("#BPM 120\n" + content), &chart, false, false, cancel);
    return std::unique_ptr<bms_parser::Chart>(chart);
  };

  {
    const auto chart = parse("#PLAYLEVEL +007\n");
    ASSERT_EQ(std::string("+007"), chart->Meta.PlayLevelText,
              "chart_provenance_playlevel_authored_integer: ");
  }
  {
    const auto chart = parse("#PLAYLEVEL   +007  \n");
    ASSERT_EQ(std::string("+007"), chart->Meta.PlayLevelText,
              "chart_provenance_playlevel_matches_java_trim: ");
  }
  {
    const auto chart = parse("#PLAYLEVEL 7.5\n");
    ASSERT_EQ(7.5, chart->Meta.PlayLevel, "chart_provenance_playlevel_numeric_decimal: ");
    ASSERT_EQ(std::string("7.5"), chart->Meta.PlayLevelText,
              "chart_provenance_playlevel_authored_decimal: ");
  }
  {
    const auto chart = parse("#CHARSET UTF-8\n#PLAYLEVEL １２\n");
    ASSERT_EQ(std::string("１２"), chart->Meta.PlayLevelText,
              "chart_provenance_playlevel_fullwidth_text: ");
    ASSERT_EQ(12.0, chart->Meta.PlayLevel, "chart_provenance_playlevel_fullwidth_number: ");
  }
  {
    const auto chart = parse("#PLAYLEVEL not-a-level\n");
    ASSERT_EQ(std::string("not-a-level"), chart->Meta.PlayLevelText,
              "chart_provenance_playlevel_authored_invalid: ");
  }
  return 0;
}

int runPrepMetadataTests() {
  {
    const std::string content =
        "#TITLE prevalent-bpm\n"
        "#BPM 999\n"
        "#BPM01 120\n"
        "#BPM02 180\n"
        "#00108:01\n"
        "#00208:02\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(999.0, chart->Meta.Bpm, "prep_meta_chart_bpm: ");
    ASSERT_EQ(120.0, chart->Meta.MostPrevalentBpm,
              "prep_meta_most_prevalent_bpm: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE guessed-beats\n"
        "#BPM 120\n"
        "#00102:0.75\n"
        "#00111:01\n"
        "#00202:0.75\n"
        "#00211:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(3, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_3_4: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE six-eight-opening\n"
        "#BPM 220\n"
        "#00002:2\n"
        "#00102:0.75\n"
        "#00111:010101010101\n"
        "#00202:0.75\n"
        "#00211:010101010101\n"
        "#00302:0.75\n"
        "#00311:010101010101\n"
        "#00402:0.75\n"
        "#00411:010101010101\n"
        "#00502:0.75\n"
        "#00511:010101010101\n"
        "#00602:0.75\n"
        "#00611:010101010101\n"
        "#00702:0.75\n"
        "#00711:010101010101\n"
        "#00802:0.75\n"
        "#00811:010101010101\n"
        "#00911:01\n"
        "#01011:01\n"
        "#01111:01\n"
        "#01211:01\n"
        "#01311:01\n"
        "#01411:01\n"
        "#01511:01\n"
        "#01611:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(6, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_6_8_timelines: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE dense-six-eight-after-pickup\n"
        "#BPM 90\n"
        "#00011:0001\n"
        "#00102:0.75\n"
        "#00111:0101010101010101\n"
        "#00202:0.75\n"
        "#00211:0101010101010101\n"
        "#00302:0.75\n"
        "#00311:0101010101010101\n"
        "#00402:0.75\n"
        "#00411:0101010101010101\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(6, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_dense_6_8_after_pickup: ");
    ASSERT_EQ(180.0, chart->Meta.GuessedBeatBpm,
              "prep_meta_guessed_beat_bpm_dense_6_8_after_pickup: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE three-four-after-paired-opening\n"
        "#BPM 200\n"
        "#00002:1.5\n"
        "#00102:1.5\n"
        "#00101:01\n"
        "#00202:0.75\n"
        "#00211:010101010101\n"
        "#00302:0.75\n"
        "#00311:010101010101\n"
        "#00402:0.75\n"
        "#00411:010101010101\n"
        "#00502:0.75\n"
        "#00511:010101010101\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(3, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_3_4_after_paired_opening: ");
    ASSERT_EQ(200.0, chart->Meta.GuessedBeatBpm,
              "prep_meta_guessed_beat_bpm_3_4_after_paired_opening: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE three-four-opening\n"
        "#BPM 220\n"
        "#00002:2\n"
        "#00102:0.75\n"
        "#00111:010101\n"
        "#00202:0.75\n"
        "#00211:010101\n"
        "#00302:0.75\n"
        "#00311:010101\n"
        "#00402:0.75\n"
        "#00411:010101\n"
        "#00502:0.75\n"
        "#00511:010101\n"
        "#00602:0.75\n"
        "#00611:010101\n"
        "#00702:0.75\n"
        "#00711:010101\n"
        "#00802:0.75\n"
        "#00811:010101\n"
        "#00911:01\n"
        "#01011:01\n"
        "#01111:01\n"
        "#01211:01\n"
        "#01311:01\n"
        "#01411:01\n"
        "#01511:01\n"
        "#01611:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(3, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_3_4_timelines: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE early-audible-six\n"
        "#BPM 120\n"
        "#00004:01\n"
        "#00102:1.5\n"
        "#00101:01\n"
        "#00202:1.5\n"
        "#00201:01\n"
        "#00302:1.5\n"
        "#00301:01\n"
        "#00402:1.5\n"
        "#00401:01\n"
        "#00501:01\n"
        "#00601:01\n"
        "#00701:01\n"
        "#00801:01\n"
        "#00901:01\n"
        "#01001:01\n"
        "#01101:01\n"
        "#01201:01\n"
        "#01301:01\n"
        "#01401:01\n"
        "#01501:01\n"
        "#01601:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(6, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_early_audible: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE starting-five\n"
        "#BPM 120\n"
        "#00002:1.25\n"
        "#00011:01\n"
        "#00102:1.25\n"
        "#00111:01\n"
        "#00202:1.25\n"
        "#00211:01\n"
        "#00302:1.25\n"
        "#00311:01\n"
        "#00402:1.5\n"
        "#00411:01\n"
        "#00502:1.5\n"
        "#00511:01\n"
        "#00602:1.5\n"
        "#00611:01\n"
        "#00702:1.5\n"
        "#00711:01\n"
        "#00802:1.5\n"
        "#00811:01\n"
        "#00902:1.5\n"
        "#00911:01\n"
        "#01002:1.5\n"
        "#01011:01\n"
        "#01102:1.5\n"
        "#01111:01\n"
        "#01202:1.5\n"
        "#01211:01\n"
        "#01302:1.5\n"
        "#01311:01\n"
        "#01402:1.5\n"
        "#01411:01\n"
        "#01502:1.5\n"
        "#01511:01\n"
        "#01602:1.5\n"
        "#01611:01\n"
        "#01702:1.5\n"
        "#01711:01\n"
        "#01802:1.5\n"
        "#01811:01\n"
        "#01902:1.5\n"
        "#01911:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(5, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_starting_five: ");
    ASSERT_EQ(120.0, chart->Meta.GuessedBeatBpm,
              "prep_meta_guessed_beat_bpm_starting_five: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE starting-five-after-pickup\n"
        "#BPM 120\n"
        "#00011:01\n"
        "#00102:1.25\n"
        "#00111:01\n"
        "#00202:1.25\n"
        "#00211:01\n"
        "#00302:1.25\n"
        "#00311:01\n"
        "#00402:1.5\n"
        "#00411:01\n"
        "#00502:1.5\n"
        "#00511:01\n"
        "#00602:1.5\n"
        "#00611:01\n"
        "#00702:1.5\n"
        "#00711:01\n"
        "#00802:1.5\n"
        "#00811:01\n"
        "#00902:1.5\n"
        "#00911:01\n"
        "#01002:1.5\n"
        "#01011:01\n"
        "#01102:1.5\n"
        "#01111:01\n"
        "#01202:1.5\n"
        "#01211:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(5, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_pickup_yields_start_weight: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE starting-five-after-insane\n"
        "#BPM 120\n"
        "#00002:0.03125\n"
        "#00011:01\n"
        "#00102:1.25\n"
        "#00111:01\n"
        "#00202:1.5\n"
        "#00211:01\n"
        "#00302:1.5\n"
        "#00311:01\n"
        "#00402:1.5\n"
        "#00411:01\n"
        "#00502:1.5\n"
        "#00511:01\n"
        "#00602:1.5\n"
        "#00611:01\n"
        "#00702:1.5\n"
        "#00711:01\n"
        "#00802:1.5\n"
        "#00811:01\n"
        "#00902:1.5\n"
        "#00911:01\n"
        "#01002:1.5\n"
        "#01011:01\n"
        "#01102:1.5\n"
        "#01111:01\n"
        "#01202:1.5\n"
        "#01211:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(5, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_insane_yields_start_weight: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE starting-five-after-fast-bpm\n"
        "#BPM 10000\n"
        "#00011:01\n"
        "#00103:78\n"
        "#00102:1.25\n"
        "#00111:01\n"
        "#00202:1.5\n"
        "#00211:01\n"
        "#00302:1.5\n"
        "#00311:01\n"
        "#00402:1.5\n"
        "#00411:01\n"
        "#00502:1.5\n"
        "#00511:01\n"
        "#00602:1.5\n"
        "#00611:01\n"
        "#00702:1.5\n"
        "#00711:01\n"
        "#00802:1.5\n"
        "#00811:01\n"
        "#00902:1.5\n"
        "#00911:01\n"
        "#01002:1.5\n"
        "#01011:01\n"
        "#01102:1.5\n"
        "#01111:01\n"
        "#01202:1.5\n"
        "#01211:01\n"
        "#01302:1.5\n"
        "#01311:01\n"
        "#01402:1.5\n"
        "#01411:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(5, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_fast_bpm_yields_start_weight: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE starting-five-after-slow-bpm\n"
        "#BPM 1\n"
        "#00011:01\n"
        "#00103:78\n"
        "#00102:1.25\n"
        "#00111:01\n"
        "#00202:1.5\n"
        "#00211:01\n"
        "#00302:1.5\n"
        "#00311:01\n"
        "#00402:1.5\n"
        "#00411:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(5, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_slow_bpm_yields_start_weight: ");
    delete chart;
  }
  {
    const std::string content =
        "#TITLE default-beats\n"
        "#BPM 120\n"
        "#00111:01\n";
    bms_parser::Chart *chart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &chart, false, false, cancel);
    ASSERT_EQ(4, chart->Meta.GuessedBeatsPerMeasure,
              "prep_meta_guessed_beats_default: ");
    delete chart;
  }
  return 0;
}

int runPlayableEndTimeTests() {
  // Pinned Beatoraja c2ed5db1a46145ed10790c3872f717e95b59db9d
  // BMSModel#getLastNoteTime walks backwards through lane notes only,
  // including long-note tails and mines. Background audio, BGA, and invisible
  // rows after the last playable lane event must not extend gameplay end time.
  const std::string content =
      "#BPM 120\n"
      "#00111:01\n"
      "#00251:01\n"
      "#00351:01\n"
      "#004D1:01\n"
      "#00501:01\n"
      "#00631:01\n"
      "#00704:01\n";

  for (const bool metaOnly : {false, true}) {
    bms_parser::Chart *rawChart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(content), &rawChart, false, metaOnly,
                 cancel);
    std::unique_ptr<bms_parser::Chart> chart(rawChart);
    const char *const playLengthDescription =
        metaOnly ? "play_length_meta_only_uses_last_lane_note: "
                 : "play_length_uses_last_lane_note: ";
    const char *const tailDescription =
        metaOnly ? "play_length_meta_only_ignores_nonplayable_tail: "
                 : "play_length_ignores_nonplayable_tail: ";
    const bool hasNonplayableTail =
        chart->Meta.TotalLength > chart->Meta.PlayLength;

    ASSERT_EQ(8000000LL, chart->Meta.PlayLength, playLengthDescription);
    ASSERT_EQ(true, hasNonplayableTail, tailDescription);
  }

  // Beatoraja's BMS decoder keeps 5x/6x channel objects as lane notes under
  // a #LNTYPE 2 header. Their tail is therefore still visible to
  // BMSModel#getLastNoteTime.
  const std::string chargeNoteContent =
      "#BPM 120\n"
      "#LNTYPE 2\n"
      "#00151:01\n"
      "#00351:01\n"
      "#00501:01\n";
  for (const bool metaOnly : {false, true}) {
    bms_parser::Chart *rawChart = nullptr;
    std::atomic_bool cancel = false;
    bms_parser::Parser parser;
    parser.Parse(bytesFromString(chargeNoteContent), &rawChart, false,
                 metaOnly, cancel);
    std::unique_ptr<bms_parser::Chart> chart(rawChart);
    const char *const chargeNoteDescription =
        metaOnly ? "play_length_meta_only_includes_lntype_two_tail: "
                 : "play_length_includes_lntype_two_tail: ";
    ASSERT_EQ(6000000LL, chart->Meta.PlayLength,
              chargeNoteDescription);
  }
  return 0;
}

int runSpeedObjectTests() {
  // Pinned Beatoraja c2ed5db1a46145ed10790c3872f717e95b59db9d uses
  // #SPEEDxx definitions through channel SP (base-36 1033). A SPEED object
  // remains distinguishable from its propagated multiplier so LaneRenderer
  // can interpolate only between authored objects.
  const std::string content =
      "#BPM 120\n"
      "#SPEED01 0.5\n"
      "#SPEED02 1.5\n"
      "#000SP:0102\n"
      "#00111:01\n";
  bms_parser::Chart *rawChart = nullptr;
  std::atomic_bool cancel = false;
  bms_parser::Parser parser;
  parser.Parse(bytesFromString(content), &rawChart, false, false, cancel);
  std::unique_ptr<bms_parser::Chart> chart(rawChart);

  ASSERT_EQ(true, chart->Measures[0]->TimeLines[0]->HasSpeedObject,
            "speed_object_marks_first_authored_point: ");
  ASSERT_EQ(0.5, chart->Measures[0]->TimeLines[0]->Speed,
            "speed_object_reads_first_multiplier: ");
  ASSERT_EQ(true, chart->Measures[0]->TimeLines[1]->HasSpeedObject,
            "speed_object_marks_second_authored_point: ");
  ASSERT_EQ(1.5, chart->Measures[0]->TimeLines[1]->Speed,
            "speed_object_reads_second_multiplier: ");
  ASSERT_EQ(false, chart->Measures[1]->TimeLines[0]->HasSpeedObject,
            "speed_object_does_not_mark_inherited_timeline: ");
  ASSERT_EQ(1.5, chart->Measures[1]->TimeLines[0]->Speed,
            "speed_object_propagates_last_multiplier: ");
  return 0;
}

#include "HashTests.h"
#include "ScratchTests.h"
#include "ScanTests.h"
#include "ParserCorrectnessTests.h"
#include "ParserStreamingTests.h"
#include "BeatorajaLongNoteTests.h"

#include "bmson_tests.h"

int main() {
  if (const int result = runBmsonTests(); result != 0) return result;
  if (const int result = runBeatorajaLongNoteTests(); result != 0) return result;
  if (const int result = runParserStreamingTests(); result != 0) return result;
  if (const int result = runParserCorrectnessTests(); result != 0) return result;
  if (const int result = runParserCollisionStressTests(); result != 0) return result;
  if (const int result = runScratchStorageTests(); result != 0) return result;
  if (const int result = runScanTests(); result != 0) return result;
  if (const int result = runHashBoundaryTests(); result != 0) return result;
  if (const int result = runParserHashBoundaryTests(); result != 0) return result;
  if (const int result = runEncodingPreservationTests(); result != 0) return result;
  if (const int result = runJudgeRankHeaderTests(); result != 0) return result;
  {
    bms_parser::ChartMeta meta;
    meta.KeyMode = 17;
    std::vector<int> expected;
    for (int lane = 0; lane < meta.KeyMode; ++lane) {
      expected.push_back(lane);
    }
    ASSERT_EQ(joinLaneIndices(expected),
              joinLaneIndices(meta.GetKeyLaneIndices()),
              "chart_meta_arbitrary_key_lanes: ");
    ASSERT_EQ(joinLaneIndices(expected),
              joinLaneIndices(meta.GetTotalLaneIndices()),
              "chart_meta_arbitrary_total_lanes: ");
  }
  const int encodingTestResult = runEncodingTests();
  if (encodingTestResult != 0) {
    return encodingTestResult;
  }

  const int longNoteTypeTestResult = runLongNoteTypeTests();
  if (longNoteTypeTestResult != 0) {
    return longNoteTypeTestResult;
  }
  if (const int result = runChartProvenanceTests(); result != 0) {
    return result;
  }

  if (const int result = runPrepMetadataTests(); result != 0) {
    return result;
  }
  if (const int result = runPlayableEndTimeTests(); result != 0) {
    return result;
  }
  if (const int result = runSpeedObjectTests(); result != 0) {
    return result;
  }
  if (const int result = runBgaPoorSequenceTests(); result != 0) {
    return result;
  }

  // read inputs from ./testcases/**/*.bme and ./testcases/**/*.bms
  std::vector<std::filesystem::path> inputs;
  for (auto &p : std::filesystem::recursive_directory_iterator("./testcases")) {
    if (!p.is_regular_file()) {
      continue;
    }
    const auto extension = p.path().extension();
    if (extension == ".bme" || extension == ".bms") {
      inputs.push_back(p.path());
    }
  }
  std::sort(inputs.begin(), inputs.end());

  for (auto &input : inputs) {
    std::filesystem::path output_path = input;
    output_path.replace_extension(".output");
    if (std::filesystem::exists(output_path)) {
      std::cout << "Testing " << input << "..." << std::endl;
      bms_parser::Chart *chart;
      std::atomic_bool cancel = false;
      bms_parser::Parser parser;
      parser.Parse(input.wstring(), &chart, false, false, cancel);
      std::ifstream ifs(output_path);
      std::string line;
      while (std::getline(ifs, line)) {
        if (line.rfind("md5: ", 0) == 0) {
          auto out = line.substr(5);
          ASSERT_EQ(out, chart->Meta.MD5, "md5: ");
        } else if (line.rfind("sha256: ", 0) == 0) {
          auto out = line.substr(8);
          ASSERT_EQ(out, chart->Meta.SHA256, "sha256: ");
        } else if (line.rfind("title: ", 0) == 0) {
          auto out = line.substr(7);
          ASSERT_EQ(out, chart->Meta.Title, "title: ");
        } else if (line.rfind("artist: ", 0) == 0) {
          auto out = line.substr(8);
          ASSERT_EQ(out, chart->Meta.Artist, "artist: ");
        } else if (line.rfind("genre: ", 0) == 0) {
          auto out = line.substr(7);
          ASSERT_EQ(out, chart->Meta.Genre, "genre: ");
        } else if (line.rfind("subartist: ", 0) == 0) {
          auto out = line.substr(11);
          ASSERT_EQ(out, chart->Meta.SubArtist, "subartist: ");
        } else if (line.rfind("total: ", 0) == 0) {
          auto out = std::stod(line.substr(7));
          ASSERT_EQ(out, chart->Meta.Total, "total: ");
        } else if (line.rfind("total_notes: ", 0) == 0) {
          auto out = std::stoi(line.substr(13));
          ASSERT_EQ(out, chart->Meta.TotalNotes, "total_notes: ");
        } else if (line.rfind("total_backspin_notes: ", 0) == 0) {
          auto out = std::stoi(line.substr(22));
          ASSERT_EQ(out, chart->Meta.TotalBackSpinNotes,
                    "total_backspin_notes: ");
        } else if (line.rfind("total_long_notes: ", 0) == 0) {
          auto out = std::stoi(line.substr(18));
          ASSERT_EQ(out, chart->Meta.TotalLongNotes, "total_long_notes: ");
        } else if (line.rfind("total_scratch_notes: ", 0) == 0) {
          auto out = std::stoi(line.substr(21));
          ASSERT_EQ(out, chart->Meta.TotalScratchNotes,
                    "total_scratch_notes: ");
        } else if (line.rfind("total_landmine_notes: ", 0) == 0) {
          auto out = std::stoi(line.substr(22));
          ASSERT_EQ(out, chart->Meta.TotalLandmineNotes,
                    "total_landmine_notes: ");
        } else if (line.rfind("min_bpm: ", 0) == 0) {
          auto out = std::stod(line.substr(9));
          ASSERT_EQ(out, chart->Meta.MinBpm, "min_bpm: ");
        } else if (line.rfind("max_bpm: ", 0) == 0) {
          auto out = std::stod(line.substr(9));
          ASSERT_EQ(out, chart->Meta.MaxBpm, "max_bpm: ");
        } else if (line.rfind("bpm: ", 0) == 0) {
          auto out = std::stod(line.substr(5));
          ASSERT_EQ(out, chart->Meta.Bpm, "bpm: ");
        } else if (line.rfind("most_prevalent_bpm: ", 0) == 0) {
          auto out = std::stod(line.substr(20));
          ASSERT_EQ(out, chart->Meta.MostPrevalentBpm,
                    "most_prevalent_bpm: ");
        } else if (line.rfind("guessed_beats_per_measure: ", 0) == 0) {
          auto out = std::stoi(line.substr(27));
          ASSERT_EQ(out, chart->Meta.GuessedBeatsPerMeasure,
                    "guessed_beats_per_measure: ");
        } else if (line.rfind("guessed_beat_bpm: ", 0) == 0) {
          auto out = std::stod(line.substr(18));
          ASSERT_EQ(out, chart->Meta.GuessedBeatBpm, "guessed_beat_bpm: ");
        } else if (line.rfind("minbpm: ", 0) == 0) {
          auto out = std::stod(line.substr(8));
          ASSERT_EQ(out, chart->Meta.MinBpm, "minbpm: ");
        } else if (line.rfind("maxbpm: ", 0) == 0) {
          auto out = std::stod(line.substr(8));
          ASSERT_EQ(out, chart->Meta.MaxBpm, "maxbpm: ");
        } else if (line.rfind("is_dp: ", 0) == 0) {
          auto out = line.substr(7) == "true";
          ASSERT_EQ(out, chart->Meta.IsDP, "is_dp: ");
        } else if (line.rfind("key_mode: ", 0) == 0) {
          auto out = std::stoi(line.substr(10));
          ASSERT_EQ(out, chart->Meta.KeyMode, "key_mode: ");
        } else if (line.rfind("difficulty: ", 0) == 0) {
          auto out = std::stoi(line.substr(12));
          ASSERT_EQ(out, chart->Meta.Difficulty, "difficulty: ");
        } else if (line.rfind("playlevel: ", 0) == 0) {
          auto out = std::stoi(line.substr(11));
          ASSERT_EQ(out, chart->Meta.PlayLevel, "playlevel: ");
        } else if (line.rfind("player: ", 0) == 0) {
          auto out = std::stoi(line.substr(8));
          ASSERT_EQ(out, chart->Meta.Player, "player: ");
        } else if (line.rfind("rank: ", 0) == 0) {
          auto out = std::stoi(line.substr(6));
          ASSERT_EQ(out, chart->Meta.Rank, "rank: ");
        } else if (line.rfind("playlength: ", 0) == 0) {
          auto out = std::stoi(line.substr(11));
          ASSERT_EQ(out, chart->Meta.PlayLength, "playlength: ");
        } else if (line.rfind("note_lanes_by_timeline: ", 0) == 0) {
          const std::string prefix = "note_lanes_by_timeline: ";
          auto out = line.substr(prefix.length());
          ASSERT_EQ(out, noteLanesByTimeline(chart),
                    "note_lanes_by_timeline: ");
        } else if (line.rfind("total_lane_indices: ", 0) == 0) {
          const std::string prefix = "total_lane_indices: ";
          auto out = line.substr(prefix.length());
          ASSERT_EQ(out, joinLaneIndices(chart->Meta.GetTotalLaneIndices()),
                    "total_lane_indices: ");
        }
      }
      delete chart;
      std::cout << "\tPass" << std::endl;
    }
  }

  if (const int result = runParserRandomTests(); result != 0) {
    return result;
  }
  if (const int result = runReferencedWavTests(); result != 0) {
    return result;
  }
  return runModifierTests();
}
