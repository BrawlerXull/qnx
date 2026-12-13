// Project configuration (.qnxport.json), toolchain-file generation and build/deploy command lines.
#pragma once
#include <string>
#include <vector>

namespace qnxport {

struct Config {
  std::string arch = "aarch64le";  // aarch64le | x86_64
  // SDP access: "docker" (SDP in a Docker volume — required on macOS) or "local".
  std::string sdpMode = "docker";
  std::string sdpImage = "qnxport/sdp:8.0";
  std::string sdpVolume = "qnx-sdp";
  std::string sdpEnv = "/root/qnx800/qnxsdp-env.sh";
  // QNX target over SSH (QEMU VM or a real board)
  std::string host = "localhost";
  int port = 2222;
  std::string user = "root";
  std::string dir = "/data/home/root/qnxport";
  std::string identity;  // SSH private key; defaults to the key `qnxport target image` made, if present
  std::vector<std::string> artifacts;
  std::string run;
};

inline constexpr const char* kConfigFile = ".qnxport.json";

/** Per-user state for the QEMU target: $QNXPORT_HOME, else ~/.qnxport/target. */
std::string targetHome();

Config loadConfig(const std::string& root);         // defaults when the file is missing
std::string configJson(const Config& c);            // pretty-printed
bool validArch(const std::string& a);

std::string qccVariant(const std::string& arch, bool cxx);
std::string hostTriple(const std::string& arch);
std::string cmakeToolchain(const std::string& arch);
std::string mesonCrossFile(const std::string& arch);

/** Shell lines (run with the SDP environment sourced) that build a project with the given build system. */
std::vector<std::string> buildCommands(const std::string& buildSystem, const std::string& arch);

/** argv that runs `cmds` with the SDP environment, locally or in Docker. */
std::vector<std::string> sdpArgv(const Config& c, const std::string& root, const std::vector<std::string>& cmds);
std::vector<std::string> sshArgv(const Config& c, const std::string& remote);
std::vector<std::string> scpArgv(const Config& c, const std::vector<std::string>& files);
/** Copy one file from the target to the host. */
std::vector<std::string> scpFromArgv(const Config& c, const std::string& remote, const std::string& local);

}  // namespace qnxport
