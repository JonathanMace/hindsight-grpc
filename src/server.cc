/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "hindsightgrpc/server.h"
#include "hindsightgrpc/topology.h"
#include "tracing/opentelemetry.h"
#include "tracing/hindsight_opentelemetry.h"
#include <map>
#include <argp.h>


const char *program_version = "hindsight-grpc 1.0";
const char *program_bug_address = "<cld-science@mpi-sws.org>";
static char doc[] = "A gRPC-based benchmarking program for building a topology"
                    " of RPC servers that connect to each other.  Addresses "
                    "and topologies are provided via a config file -- see the "
                    "config directory for examples.\n"
                    "To run a standalone server, run ./server standalone -- "
                    "otherwise, SERV must be specified along with an addresses"
                    " and topology file, and SERV must be defined in the topol"
                    "ogy file and match the serv argument given to the hindsig"
                    "t agent.";
static char args_doc[] = "SERV";

static struct argp_option options[] = {
  {"concurrency",  'c', "NUM",  0,  "The server concurrency, ie the number of request processing threads to run" },
  {"hindsight",  'h', 0,  0,  "Enable hindsight tracing.  Cannot be used in conjunction with --stdout or --jaeger" },
  {"stdout",  's', 0,  0,  "Enable stdout tracing.  Prints spans to stdout.  Cannot be used in conjunction with --hindsight or --jaeger" },
  {"jaeger",  'j', 0,  0,  "Enable jaeger tracing.  Cannot be used in conjunction with --hindsight or --stdout" },
  {"nocompute",  'n', 0,  0,  "Disables RPC computation, overriding the `exec` value from the topology file.  This makes all RPCs do no computation and return immediately." },
  {"topology", 't', "FILE", 0, "A topology file.  This is required.  See config/example_topology.json for an example." },
  {"addresses", 'a', "FILE", 0, "An addresses file.  This is required.  See config/example_addresses.json for an example." },
  { 0 }
};

struct arguments {
  bool hindsight_enabled;
  bool stdout_enabled;
  bool jaeger_enabled;
  bool nocompute;
  int server_threads;
  char* service_name;
  char* topology_filename;
  char* addresses_filename;
};

static error_t parse_opt (int key, char *arg, struct argp_state *state) {
  struct arguments *arguments = (struct arguments*) state->input;

  switch (key)
    {
    case 'c':
      arguments->server_threads = atoi(arg);
      break;
    case 'h':
      arguments->hindsight_enabled = true;
      break;
    case 's':
      arguments->stdout_enabled = true;
      break;
    case 'j':
      arguments->jaeger_enabled = true;
      break;
    case 'n':
      arguments->nocompute = true;
      break;
    case 't':
      arguments->topology_filename = arg;
      break;
    case 'a':
      arguments->addresses_filename = arg;
      break;
    case ARGP_KEY_ARG:
      if (state->arg_num >= 1)
        /* Too many arguments. */
        argp_usage (state);

      arguments->service_name = arg;
      break;

    case ARGP_KEY_END:
      if (state->arg_num < 1)
        /* Not enough arguments. */
        argp_usage (state);
      break;

    default:
      return ARGP_ERR_UNKNOWN;
    }
  return 0;
}

static struct argp argp = { options, parse_opt, args_doc, doc };

char standalone_service_name[] = "service1";
char standalone_topology_filename[] = "../config/single_server_topology.json";
char standalone_addresses_filename[] = "../config/single_server_addresses.json";

int main(int argc, char** argv) {

  struct arguments arguments;

  /* Default values. */
  arguments.hindsight_enabled = false;
  arguments.stdout_enabled = false;
  arguments.nocompute = false;
  arguments.server_threads = 1;
  arguments.service_name = NULL;
  arguments.topology_filename = NULL;
  arguments.addresses_filename = NULL;

  /* Parse the arguments */
  argp_parse (&argp, argc, argv, 0, 0, &arguments);

  /* If 'standalone' is specified as the service name, it is a special case */
  if (strcmp(arguments.service_name, "standalone") == 0) {
    std::cout << "Using the built-in standalone configuration" << std::endl;
    arguments.service_name = standalone_service_name;
    arguments.topology_filename = standalone_topology_filename;
    arguments.addresses_filename = standalone_addresses_filename;
  }

  /* Load the topology file */
  if (arguments.topology_filename == NULL) {
    std::cerr << "Expected a topology file to be specified" << std::endl;
    return 0;
  }
  std::cout << "Loading topology from " << arguments.topology_filename << std::endl;
  json config = hindsightgrpc::parse_config(arguments.topology_filename);

  /* Load the addresses */
  if (arguments.addresses_filename == NULL) {
    std::cerr << "Expected an addresses file to be specified" << std::endl;
    return 0;
  }
  std::cout << "Loading addresses from " << arguments.addresses_filename << std::endl;
  json addr_config = hindsightgrpc::parse_config(arguments.addresses_filename);
  std::map<std::string, hindsightgrpc::AddressInfo> addresses = hindsightgrpc::get_address_map(addr_config);
  
  /* Find the named service */
  hindsightgrpc::ServiceConfig service_config = hindsightgrpc::get_service_config(config, arguments.service_name, addresses);
  if (service_config.Name() == "") {
    std::cerr << "Unable to find service " << arguments.service_name << " in topology " << arguments.topology_filename << std::endl;
    return 1; 
  }

  /* Generate the matrix multiplication configs for the APIs */
  service_config.generate_matrix_configs();
  service_config.print_matrix_configs();

  /* LEGACY: Enable or disable hindsight globally */
  // hindsightgrpc::set_hindsight_status(arguments.hindsight_enabled);
  // std::string status = (arguments.hindsight_enabled) ? "enabled" : "disabled";
  // std::cout << "Hindsight is " << status << std::endl;

  

  /* Configure tracing */
  if (arguments.hindsight_enabled) {
    hindsightgrpc::AddressInfo info = addresses[arguments.service_name];
    std::string breadcrumb = info.hostname + ":" + info.agent_port;
    hindsightgrpc::initHindsightOpenTelemetry(std::string(arguments.service_name), breadcrumb);
  } else if (arguments.stdout_enabled) {
    hindsightgrpc::initStdoutOpenTelemetry();    
  } else if (arguments.jaeger_enabled) {
    hindsightgrpc::initJaegerOpenTelemetry("127.0.0.1", 6832);
  } else {
    hindsightgrpc::initNoopOpenTelemetry();
  }

  // Start the server
  hindsightgrpc::ServerImpl server(service_config, addresses, arguments.nocompute);
  server.Run(arguments.server_threads);
  server.Join();

  return 0;
}
