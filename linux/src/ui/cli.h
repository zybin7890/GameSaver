#pragma once

#include "sv_types.h"

bool sv_cli_is_subcommand ( const char* arg );
int  sv_cli_run ( int argc, char** argv );
void sv_cli_print_help ( void );
