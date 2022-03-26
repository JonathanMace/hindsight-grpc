/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "tracing/hindsight_extensions.h"
#include <map>
#include <string>
#include <argp.h>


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

int main(int argc, char** argv) {

  struct arguments arguments;

  /* Parse the arguments */
  argp_parse (&argp, argc, argv, 0, 0, &arguments);

  std::cout << "Processing " << arguments.inputfile << std::endl;

  return 0;
}
