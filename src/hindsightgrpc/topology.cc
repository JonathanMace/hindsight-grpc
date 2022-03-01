/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include <fstream>
#include <iostream>
#include <map>
#include <string>

#include "topology.h"

#include <json.hpp>

using json = nlohmann::json;

namespace hindsightgrpc {
    json parse_config(std::string filename) {
        std::ifstream fin(filename);
        json j;
        fin >> j;
        return j;
    }

    ServiceConfig get_service_config(
        json global_config,
        std::string service_name,
        std::map<std::string, AddressInfo>& addresses) {
        std::map<std::string, API> apis;
        bool found = false;
        for (auto it : global_config["services"]) {
            if (it["name"] == service_name) {
            for (auto ait : it["apis"]) {
                std::vector<Outcall> children;
                for (auto chit : ait["children"]) {
                    std::string service_name(chit["service"]);
                    Outcall child = Outcall(chit["service"],
                                            chit["api"],
                                            chit["probability"],
                            addresses[service_name].get_connection_address());
                    children.push_back(child);
                }
                API api = API(ait["name"], ait["exec"], children);
                apis[ait["name"]] = api;
            }
            // We have found the service!
            found = true;
            break;
            }
        }
        if (!found) {
            service_name = "";
        }
        return ServiceConfig(service_name, apis);
    }

    std::map<std::string, AddressInfo> get_address_map(json global_config) {
        std::map<std::string, AddressInfo> addresses;

        for (auto it : global_config["addresses"]) {
            addresses[it["name"]] = AddressInfo(it["name"],
                                                it["port"],
                                                it["deploy_addr"],
                                                it["hostname"],
                                                it["agent_port"]);
        }

        return addresses;
    }
}  // namespace hindsightgrpc
