/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "tracing/hindsight_extensions.h"
#include <map>
#include <string>
#include <argp.h>
#include <fstream>
#include <sstream>
#include <vector>

extern "C" {
  #include "tracestate.h"
}

const char *program_version = "hindsight-process 1.0";
const char *program_bug_address = "<cld-science@mpi-sws.org>";
static char doc[] = "Process data received by Hindsight's backend into traces and calculate trace completion.  Takes as argument the collector data file";
static char args_doc[] = "FILENAME";

static struct argp_option options[] = {
  { 0 }
};

struct arguments {
  std::string inputfile;
  std::string outputfile;
};

static error_t parse_opt (int key, char *arg, struct argp_state *state) {
  struct arguments *arguments = (struct arguments*) state->input;

  switch (key)
    {
    case ARGP_KEY_ARG:
      if (state->arg_num >= 1)
        /* Too many arguments. */
        argp_usage (state);

      arguments->inputfile = std::string(arg);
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

int readLengthPrefixed(std::fstream &f, char* &dst) {
  char szbuf[4];
  if (!f.read(szbuf, 4)) {
    return 0;
  }
  int size = *((int*) &szbuf);
  if (size < 0 || size > (1024 * 1024 * 100)) {
    std::cout << "Likely invalid size " << size << " read" << std::endl;
    return 0;
  }
  dst = (char*) malloc(size);
  if (!f.read(dst, size)) {
    free(dst);
    dst = nullptr;
    return 0;
  }
  return size;
}

class RawHindsightBuffer {
public:
  std::string source_agent;
  TraceHeader* header;
  size_t size;
  char* buf;

  std::string str() {
    std::stringstream s;
    s << "Buffer[";
    s << "Agent=" << source_agent;
    s << ", TraceID=" << header->trace_id;
    s << ", N=" << header->buffer_number;
    s << "]";
    return s.str();
  }
};

class RawHindsightTrace {
public:
  

};

RawHindsightBuffer* readNextBuffer(std::fstream &f) {
  char* agentbuf;
  int agentsize = readLengthPrefixed(f, agentbuf);
  if (agentsize == 0) {
    std::cout << "Reached EOF" << std::endl;
    return nullptr;
  }

  char* buf;
  int bufsize = readLengthPrefixed(f, buf);
  if (bufsize == 0) {
    std::cout << "Reached EOF" << std::endl;
    free(agentbuf);
    return nullptr;
  }

  if (bufsize < 32) {
    std::cout << "Warning: invalid buffer encountered, with size " << bufsize << std::endl;
    free(agentbuf);
    free(buf);
    return nullptr;
  }

  RawHindsightBuffer* b = new RawHindsightBuffer();
  b->source_agent = std::string(agentbuf, agentsize);
  b->size = bufsize;
  b->buf = buf;
  b->header = (TraceHeader*) b->buf;

  return b;
}

std::vector<RawHindsightBuffer*> readBuffers(std::string filename) {
  std::fstream f(filename, std::ios_base::in);

  f.seekg(0, std::ios::end);
  size_t length = f.tellg();
  f.seekg(0, std::ios::beg);
  std::cout << filename << " has length " << length << std::endl;

  std::vector<RawHindsightBuffer*> buffers;
  while (f.peek() != EOF) {
    RawHindsightBuffer* b = readNextBuffer(f);
    if (b != nullptr) {
      buffers.push_back(b);
    }
  }

  return buffers;
}

void process(std::string filename) {
  std::vector<RawHindsightBuffer*> buffers = readBuffers(filename);

  std::cout << "Read " << buffers.size() << " buffers from " << filename << std::endl;

  for (auto &buffer : buffers) {
    std::cout << buffer->str() << std::endl;
  }
}

int main(int argc, char** argv) {

  struct arguments arguments;

  /* Parse the arguments */
  argp_parse (&argp, argc, argv, 0, 0, &arguments);

  std::cout << "Processing " << arguments.inputfile << std::endl;
  process(arguments.inputfile);

  return 0;
}
