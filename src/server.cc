/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "hindsightgrpc/server.h"

int main(int argc, char** argv) {
  hindsightgrpc::ServerImpl server;
  server.Run(1);
  server.Join();

  return 0;
}
