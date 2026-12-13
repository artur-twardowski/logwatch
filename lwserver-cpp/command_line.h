#ifndef LWSERVER_CPP_COMMAND_LINE_H_
#define LWSERVER_CPP_COMMAND_LINE_H_

#include <string>
#include <vector>

#include "configuration.h"

namespace lwserver {

// Reads configuration files and options. Exits on --help or invalid input.
Configuration ParseCommandLine(const std::vector<std::string>& args);

}  // namespace lwserver

#endif  // LWSERVER_CPP_COMMAND_LINE_H_
