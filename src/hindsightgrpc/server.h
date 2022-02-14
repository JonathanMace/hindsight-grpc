#ifndef _HINDSIGHT_GRPC_SERVER_H_
#define _HINDSIGHT_GRPC_SERVER_H_

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>
#include <mutex>
#include <map>

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>

extern "C" {
	#include "hindsight.h"
}

#include "helloworld.grpc.pb.h"
#include "request.h"
#include "childclient.h"

using grpc::Server;
using grpc::ServerAsyncResponseWriter;
using grpc::ServerBuilder;
using grpc::ServerCompletionQueue;
using grpc::ServerContext;
using grpc::Status;
using helloworld::Greeter;
using helloworld::HelloReply;
using helloworld::HelloRequest;

namespace hindsightgrpc {

class ServerHandler;

/* A simple async gRPC server that can run multiple threads. */
class ServerImpl final {
 public:
  ServerImpl();
  ~ServerImpl();

  /* Runs the specified number of handler threads */
  void Run(int nthreads);

  /* Initiates shutdown of the RPC server, waiting for all handlers to complete */
  void Shutdown();

  /* Waits for all handlers to complete */
  void Join();

  /* Thread-safe access to RPC clients*/
  ChildClient* GetClient(std::string address);

 public:

  Greeter::AsyncService service_;
  std::atomic_bool alive;

 private:

  // Clients to other RPC servers
  std::mutex clients_mutex;
  std::map<std::string, ChildClient*> clients;


  // Server multi-threading
  std::vector<std::thread> threads;
  std::vector<ServerHandler*> handlers;

  // gRPC bits
  std::vector<std::unique_ptr<ServerCompletionQueue>> cqs;
  std::unique_ptr<Server> server_;
  
};

/* A handler thread of a server */
class ServerHandler {
  public:
    ServerHandler(ServerImpl* server, int handlerid, ServerCompletionQueue* cq) : 
      server_(server), handlerid_(handlerid), cq_(cq), request_id_seed(0) {}
    ~ServerHandler() {}

    void Run();
    void PrepareNextRequest();

  private:
    int request_id_seed;
  
  public:
    ServerImpl* server_;
    int handlerid_;
    ServerCompletionQueue* cq_;

};

}

#endif // _HINDSIGHT_GRPC_SERVER_H_