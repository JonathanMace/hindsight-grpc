/*
 *
 * Copyright 2015 gRPC authors.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 *
 */

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <atomic>
#include <chrono>
#include <map>

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>

#include "hindsightgrpc/server.h"

#include "hindsightgrpc.grpc.pb.h"
#include <argp.h>


const char *program_version = "client 1.0";
const char *program_bug_address = "<cld-science@mpi-sws.org>";
static char doc[] = "A gRPC async client to the server.  The SERV argument specifies which server from the topology file to connect to."
                    "To run a standalone client, simply run ./server standalone";
static char args_doc[] = "SERV";

static struct argp_option options[] = {
  {"concurrency",  'c', "NUM",  0,  "The number of concurrent client threads to run.  Each thread has its own RPC client.  Default 1." },
  {"requests",  'r', "NUM",  0,  "The number of concurrent outstanding requests per client.  Default 1." },
  {"limit",  'l', "LIMIT",  0,  "The total number of requests to submit before exiting.  Set to 0 for no limit.  Default 0." },
  {"debug",  'd', 0,  0,  "Print debug information on all servers.  If debug is enabled, the default value for limit will be set to 1." },
  {"topology", 't', "FILE", 0, "A topology file.  This is required.  See config/example_topology.json for an example." },
  {"addresses", 'a', "FILE", 0, "An addresses file.  This is required.  See config/example_addresses.json for an example." },
  { 0 }
};

struct arguments {
  bool debug;
  int concurrency;
  int requests;
  int limit;
  char* service_name;
  char* topology_filename;
  char* addresses_filename;
};

static error_t parse_opt (int key, char *arg, struct argp_state *state) {
  struct arguments *arguments = (struct arguments*) state->input;

  switch (key)
    {
    case 'c':
      arguments->concurrency = atoi(arg);
      break;
    case 'r':
      arguments->requests = atoi(arg);
      break;
    case 'l':
      arguments->limit = atoi(arg);
      break;
    case 'd':
      arguments->debug = true;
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

using grpc::Channel;
using grpc::ClientAsyncResponseReader;
using grpc::ClientContext;
using grpc::CompletionQueue;
using grpc::Status;
using hindsightgrpc::HindsightGRPC;
using hindsightgrpc::ExecRequest;
using hindsightgrpc::ExecReply;

bool debug;
uint64_t time_offset;
uint64_t max_requests;
std::atomic_uint64_t sent_count;
std::atomic_uint64_t received_count;
std::atomic_uint64_t request_time;
std::atomic_uint64_t response_time;

uint64_t now() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
}
class HindsightGRPCClient {
 public:
  uint64_t trace_id_seed = 1000;
  explicit HindsightGRPCClient(std::shared_ptr<Channel> channel, const std::map<std::string, hindsightgrpc::API> apis)
      : stub_(HindsightGRPC::NewStub(channel)), apis_(apis) {}

  // Assembles the client's payload and sends it to the server.
  void Exec(const std::string& api_name) {
    request_time += now() - time_offset;
    sent_count++;
    // Data we are sending to the server.
    ExecRequest request;
    request.set_api(api_name);
    request.set_debug(debug);
    uint64_t trace_id = trace_id_seed++;
    request.mutable_hindsight()->set_trace_id(trace_id);

    // Call object to store rpc data
    AsyncClientCall* call = new AsyncClientCall;

    // Create the RPC object, but don't actually send it yet
    call->response_reader =
        stub_->PrepareAsyncExec(&call->context, request, &cq_);

    // StartCall initiates the RPC call
    call->response_reader->StartCall();

    // Register the call object to handle the RPC response
    call->response_reader->Finish(&call->reply, &call->status, (void*)call);
  }

  // Loop while listening for completed responses.
  // Prints out the response from the server.
  void AsyncCompleteRpc() {
    void* got_tag;
    bool ok = false;

    // Block until the next result is available in the completion queue "cq".
    while (cq_.Next(&got_tag, &ok)) {
      response_time += now() - time_offset;
      received_count++;

      // The tag in this example is the memory location of the call object
      AsyncClientCall* call = static_cast<AsyncClientCall*>(got_tag);

      // Verify that the request was completed successfully. Note that "ok"
      // corresponds solely to the request for updates introduced by Finish().
      if (!ok) {
        std::cout << "Error in RPC CQ" << std::endl;
        usleep(1000000);
      } else if (!call->status.ok()) {
        std::cout << "Call did not return OK status" << std::endl;
        usleep(1000000);
      }

      // Once we're complete, deallocate the call object.
      delete call;

      // Submit next call
      if (max_requests == 0 || sent_count < max_requests) {
        std::string api_name = apis_.begin()->first;
        Exec(api_name); // The actual RPC call!
      } else {
        return;
      }
    }
  }

 private:
  // struct for keeping state and data information
  struct AsyncClientCall {
    // Container for the data we expect from the server.
    ExecReply reply;

    // Context for the client. It could be used to convey extra information to
    // the server and/or tweak certain RPC behaviors.
    ClientContext context;

    // Storage for the status of the RPC upon completion.
    Status status;

    std::unique_ptr<ClientAsyncResponseReader<ExecReply>> response_reader;
  };

  // Out of the passed in Channel comes the stub, stored here, our view of the
  // server's exposed services.
  std::unique_ptr<HindsightGRPC::Stub> stub_;
  const std::map<std::string, hindsightgrpc::API> apis_;

  // The producer-consumer queue we use to communicate asynchronously with the
  // gRPC runtime.
  CompletionQueue cq_;
};

void printthread(std::atomic_bool* alive) {
  // print per second
  uint64_t next_print = now() + 1000;
  uint64_t current_count = received_count;
  while (*alive) {
    while (*alive && now() < next_print) {
      usleep(10000);
    }
    std::cout << received_count - current_count << " requests/s \n";

    next_print = now() + 1000;
    current_count = received_count;
  }
}

char standalone_service_name[] = "service1";
char standalone_topology_filename[] = "../config/single_server_topology.json";
char standalone_addresses_filename[] = "../config/single_server_addresses.json";

int main(int argc, char** argv) {

  struct arguments arguments;

  /* Default values. */
  arguments.concurrency = 1;
  arguments.requests = 1;
  arguments.debug = false;
  arguments.limit = -1;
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

  /* Load the topology file and find the named service */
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
  
  hindsightgrpc::ServiceConfig service_config = hindsightgrpc::get_service_config(config, arguments.service_name, addresses);
  if (service_config.Name() == "") {
    std::cerr << "Unable to find service " << arguments.service_name << " in topology " << arguments.topology_filename << std::endl;
    return 1; 
  }
  std::string connection_address = addresses[arguments.service_name].get_connection_address();

  // Now set up the client threads
  debug = arguments.debug;
  sent_count = 0;
  received_count = 0;
  request_time = 0;
  response_time = 0;
  time_offset = now();
  if (arguments.limit >= 0) {
    max_requests = arguments.limit;
  } else {
    max_requests = debug ? 1 : 0;
  }
  std::atomic_bool alive{true};

  std::vector<std::thread> threads;
  const std::map<std::string, hindsightgrpc::API> apis = service_config.get_apis();

  for (int i = 0; i < arguments.concurrency; i++) {
    HindsightGRPCClient* client = new HindsightGRPCClient(grpc::CreateChannel(
        connection_address, grpc::InsecureChannelCredentials()), apis);

    // Spawn reader thread that loops indefinitely
    threads.push_back(std::thread(&HindsightGRPCClient::AsyncCompleteRpc, client));

    // Initiate the first REQUESTS calls
    for (int j = 0; j < arguments.requests; j++) {
      std::string api_name = apis.begin()->first;
      client->Exec(api_name);  // The actual RPC call!
    }

  }

  std::thread printer = std::thread(&printthread, &alive);


  if (max_requests == 0) {
    std::cout << "Press control-c to quit" << std::endl << std::endl;
  }
  
  for (int i = 0; i < threads.size(); i++) {
    threads[i].join();
  }
  alive = false;
  printer.join();

  assert(sent_count == received_count);

  // cannot easily measure max and min latency because of the async nature
  std::cout << "Average latency per request is: " 
            << (response_time - request_time) / float(received_count)
            << " ms\n";

  return 0;
}
