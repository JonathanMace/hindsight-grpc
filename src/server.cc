/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "hindsightgrpc/server.h"
#include <map>

int main(int argc, char** argv) {
  // Parse command-line arguments
  if (argc < 7) {
    std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
    return 1;
  }
  // Parse command line arguments
  std::string path;
  std::string service_name;
  std::string addr_path;
  bool enable_hindsight = true;
  for (int i = 1; i < argc; ++i) {
    if (std::string(argv[i]) == "--config") {
      if ((i + 1) < argc) {
        path = argv[++i];
      } else {
        std::cerr << "--config option requires one argument" << std::endl;
        std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
        return 1;
      }
    } else if (std::string(argv[i]) == "--disable_hindsight") {
      enable_hindsight = false;
    } else if (std::string(argv[i]) == "--service") {
      if ((i+1) < argc) {
        service_name = argv[++i];
      } else {
        std::cerr << "--service option requires one argument" << std::endl;
        std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
        return 1;
      }
    } else if (std::string(argv[i]) == "--addr_config") {
      if ((i+1) < argc) {
        addr_path = argv[++i];
      } else {
        std::cerr << "--addr_config option requires one argument" << std::endl;
        std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
        return 1;
      }
    }
  }
  if (path == "") {
    std::cerr << "--config argument is required" << std::endl;
    std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
    return 1;
  } else if (service_name == "") {
    std::cerr << "--service argument is required" << std::endl;
    std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
    return 1;
  } else if (addr_path == "") { 
    std::cerr << "--addr_config argument is required" << std::endl;
    std::cerr << "Usage: " << argv[0] << " --config /path/to/config.json --addr_config /path/to/address_config.json --service service_name [--disable_hindsight]\n";
    return 1;
  }
  std::cout << "Loading Config from " << path << "\n";
  json config = hindsightgrpc::parse_config(path);
  hindsightgrpc::ServiceConfig service_config = hindsightgrpc::get_service_config(config, service_name);
  if (service_config.Name() == "") {
    std::cerr << "Unable to find service name " << service_name << " in the config file " << std::endl;
    return 1; 
  }
  std::cout << "Loading Address Config from " << path << "\n";
  json addr_config = hindsightgrpc::parse_config(addr_path);
  std::map<std::string, hindsightgrpc::AddressInfo> addresses = hindsightgrpc::get_address_map(addr_config);
  hindsightgrpc::set_hindsight_status(enable_hindsight);
  std::string status = (enable_hindsight) ? "Enabled" : "Disabled";
  std::cout << "Hindsight is " << status << "\n";
  hindsightgrpc::ServerImpl server(service_config, addresses);
  server.Run(1);
  server.Join();

  return 0;
}
