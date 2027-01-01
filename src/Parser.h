/*
 * Copyright (C) 2024 VioletXF, khoeun03
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once
#ifdef _WIN32
#include <windows.h>
#endif
#include "Chart.h"
#include <atomic>
#include <filesystem>
#include <map>
#include <memory>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/**
 *
 */
namespace bms_parser {
// Full-parse metadata/features without retaining the note/timeline graph.
// Feature flags describe declared BGA resources and effective timeline values.
struct ChartScanResult {
  ChartMeta Meta;
  bool HasBga = false;
  bool HasBpmStop = false;
  bool HasScrollChange = false;
};

// Optional wall-time breakdown for one scan. Parallel callers should sum
// these as worker time, not compare the sum directly with elapsed scan time.
struct ScanTimings {
  std::uint64_t ReadNanoseconds = 0;
  std::uint64_t HashNanoseconds = 0;
  std::uint64_t DecodeNanoseconds = 0;
  std::uint64_t ParseNanoseconds = 0;
};

// Reusable storage only: random state and chart results remain in Parser.
// Confine each workspace to one worker; no output borrows its storage.
class ScanWorkspace {
public:
  ScanWorkspace();
  ~ScanWorkspace();
  ScanWorkspace(const ScanWorkspace &) = delete;
  ScanWorkspace &operator=(const ScanWorkspace &) = delete;
private:
  struct Storage;
  std::unique_ptr<Storage> storage;
  friend class Parser;
};

class Parser {
public:
  static constexpr const char *RandomPrngId = "std::mt19937_64";

  Parser();
  // Select the original text header interpretation for unmarked saved plays.
  void SetLegacyBmsHeaders(bool enabled) { LegacyBmsHeaders = enabled; }
  // Decode source with the same charset detection as Parse, preserving line endings.
  [[nodiscard]] static std::string DecodeText(const std::vector<unsigned char> &bytes);
  static bool IsSupportedRandomPrng(const std::string &RandomPrng);
  bool SetRandomPrng(const std::string &RandomPrng);
  [[nodiscard]] const std::string &GetRandomPrng() const;
  void SetRandomSeed(unsigned int RandomSeed);
  [[nodiscard]] unsigned int GetRandomSeed() const;
  void SetRandomValues(const std::vector<int> &RandomValues);
  [[nodiscard]] const std::vector<int> &GetRandomValues() const;

  void Parse(const std::filesystem::path &path, Chart **Chart,
             bool addReadyMeasure, bool metaOnly, std::atomic_bool &bCancelled);
  ~Parser();
  void Parse(const std::vector<unsigned char> &bytes, Chart **chart,
             bool addReadyMeasure, bool metaOnly, std::atomic_bool &bCancelled);
  // A source name selects format/channel mapping (.bmson/.pms, case insensitive).
  // It is not read from disk and does not assign BmsPath or Folder.
  void Parse(const std::vector<unsigned char> &bytes, Chart **chart,
             bool addReadyMeasure, bool metaOnly, std::atomic_bool &bCancelled,
             const std::filesystem::path &sourcePath);
  [[nodiscard]] std::optional<ChartScanResult>
  Scan(const std::vector<unsigned char> &bytes, std::atomic_bool &bCancelled);
  [[nodiscard]] std::optional<ChartScanResult>
  Scan(const std::vector<unsigned char> &bytes, std::atomic_bool &bCancelled,
       const std::filesystem::path &sourcePath);
  [[nodiscard]] std::optional<ChartScanResult>
  Scan(const std::filesystem::path &path, std::atomic_bool &bCancelled);
  [[nodiscard]] std::optional<ChartScanResult>
  Scan(const std::vector<unsigned char> &bytes, std::atomic_bool &bCancelled,
       const std::filesystem::path &sourcePath, ScanWorkspace &workspace,
       ScanTimings *timings = nullptr);
  [[nodiscard]] std::optional<ChartScanResult>
  Scan(const std::filesystem::path &path, std::atomic_bool &bCancelled,
       ScanWorkspace &workspace, ScanTimings *timings = nullptr);
  static int NoWav;
  static int MetronomeWav;

private:
  void ParseInternal(const std::vector<unsigned char> &bytes, Chart **chart,
                     bool addReadyMeasure, bool metaOnly,
                     std::atomic_bool &bCancelled, ChartScanResult *scan,
                     bool pms = false, ScanWorkspace *workspace = nullptr,
                     ScanTimings *timings = nullptr);
  std::optional<ChartScanResult>
  ScanInternal(const std::vector<unsigned char> &bytes,
               std::atomic_bool &bCancelled,
               const std::filesystem::path &sourcePath,
               ScanWorkspace *workspace, ScanTimings *timings);
  // bpmTable
  std::unordered_map<int, double> BpmTable;
  std::unordered_map<int, double> StopLengthTable;
  std::unordered_map<int, double> ScrollTable;
  std::unordered_map<int, double> SpeedTable;

  bool LegacyBmsHeaders = false;
  bool UseBase62 = false;
  int Lnobj = -1;
  unsigned int Seed;
  std::string RandomPrng = RandomPrngId;
  std::vector<int> RandomValues;
  static inline int ParseHex(std::string_view Str);
  inline int ParseInt(std::string_view Str, bool forceBase36 = false) const;
  void ParseHeader(Chart *Chart, std::string_view cmd, std::string_view Xx,
                   const std::string &Value, bool shiftJis = false);
  static inline bool MatchHeader(const std::string_view &str,
                                 const std::string_view &headerUpper);
  static inline unsigned long long Gcd(unsigned long long A,
                                       unsigned long long B);
  inline bool CheckResourceIdRange(int Id) const;
  inline int ToWaveId(Chart *Chart, std::string_view Wav, bool metaOnly);
  inline void RegisterReferencedWaveId(Chart *Chart, int WavId) const;
  inline void RegisterReferencedBmpId(Chart *Chart, int BmpId,
                                      bool metaOnly) const;
#ifdef _WIN32
  static std::wstring utf8_to_path_t(const std::string &input);
#else
  static std::string utf8_to_path_t(const std::string &input);
#endif
};
} // namespace bms_parser
