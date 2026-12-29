#pragma once

#include <cstddef>
#include <cstdint>

namespace funkmelder {

// Tracks GitHub download or local upload of /node.bin for /api/firmware UI polling.
struct NodeImageJobView {
  const char* phase = "idle";
  int64_t bytes = 0;
  int64_t total = 0;
  const char* error = nullptr;
  const char* version = nullptr;
  bool active = false;
  bool can_retry = false;
};

class NodeImageJob {
public:
  void reset();
  void beginGithub(const char* version);
  void beginUpload(const char* version);
  void setPhase(const char* phase);
  void setProgress(int64_t bytes, int64_t total);
  void setError(const char* message);
  void finishOk(const char* version);
  void view(NodeImageJobView& out) const;

  std::size_t appendJson(char* out, std::size_t cap, std::size_t pos) const;

private:
  char phase_[20] = "idle";
  int64_t bytes_ = 0;
  int64_t total_ = 0;
  char error_[96]{};
  char version_[24]{};
  bool active_ = false;
  bool can_retry_ = false;
};

}  // namespace funkmelder