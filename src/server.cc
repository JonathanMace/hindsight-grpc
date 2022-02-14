
extern "C" {
	#include "hindsight.h"
}

#include "hindsightgrpc/server.h"

int main(int argc, char** argv) {
  hindsight_init("hello_world");
  hindsightgrpc::ServerImpl server;
  server.Run(1);
  server.Join();

  return 0;
}
