#include "cli.h"
#include "ui_app.h"

#include <string.h>

int main ( int argc, char** argv )
{
    if ( argc > 1 )
    {
        if ( strcmp ( argv[ 1 ], "--self-test" ) == 0 )
        {
            return sv_ui_self_test ( argc, argv );
        }
        if ( sv_cli_is_subcommand ( argv[ 1 ] ) )
        {
            return sv_cli_run ( argc, argv );
        }
        sv_cli_print_help ();
        return 1;
    }
    return sv_ui_run ( argc, argv );
}
