/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "hindsightgrpc/server.h"

int main(int argc, char** argv) {
  // Parse command-line arguments
  if (argc < 3) {
    std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json [--disable_hindsight]\n";
    return 1;
  }
  std::string path;
  bool enable_hindsight = true;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--config") {
      if ((i + 1) < argc) {
        path = argv[++i];
      } else {
        std::cerr << "--config option requires one argument" << std::endl;
        return 1;
      }
    } else if (std::string(argv[i]) == "--disable_hindsight") {
      enable_hindsight = false;
    }
  }
  std::cout << "Config path is " << path << "\n";
  hindsightgrpc::set_hindsight_status(enable_hindsight);
  std::string status = (enable_hindsight) ? "Enabled" : "Disabled";
  std::cout << "Hindsight is " << status << "\n";
  hindsightgrpc::ServerImpl server;
  server.Run(1);
  server.Join();

  return 0;
}
