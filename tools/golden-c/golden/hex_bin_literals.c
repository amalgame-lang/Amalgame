#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "_runtime.h"
#include "Amalgame_String.h"
#include "Amalgame_Collections.h"
#include "Amalgame_IO.h"
#include "Amalgame_Net.h"
#include "Amalgame_Console.h"
#include "Amalgame_Process.h"

typedef struct _Tests_Program Tests_Program;

Tests_Program* Tests_Program_new();
void Tests_Program_Main(code_string* args);
struct _Tests_Program {
};

void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

void Tests_Program_Main(code_string* args) {
    #line 5 "tests/samples/hex_bin_literals.am"
    i64 h1 = 0xFFLL;
    #line 6 "tests/samples/hex_bin_literals.am"
    i64 h2 = 0x10LL;
    #line 7 "tests/samples/hex_bin_literals.am"
    i64 h3 = 0XdeadLL;
    #line 8 "tests/samples/hex_bin_literals.am"
    i64 b1 = 10LL;
    #line 9 "tests/samples/hex_bin_literals.am"
    i64 b2 = 15LL;
    #line 10 "tests/samples/hex_bin_literals.am"
    i64 b3 = 0LL;
    #line 11 "tests/samples/hex_bin_literals.am"
    i64 sum = (h1 + h2) + b1;
    #line 12 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "h1="), String_FromInt(h1)));
    #line 13 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "h2="), String_FromInt(h2)));
    #line 14 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "h3="), String_FromInt(h3)));
    #line 15 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "b1="), String_FromInt(b1)));
    #line 16 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "b2="), String_FromInt(b2)));
    #line 17 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "b3="), String_FromInt(b3)));
    #line 18 "tests/samples/hex_bin_literals.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "sum="), String_FromInt(sum)));
}


__thread AmalgameException* _am_ex_top;

int main(int argc, char** argv) {
    GC_INIT();
    code_runtime_init_args(argc, argv);
    _am_ex_top = &_am_ex;
    if (setjmp(_am_ex.env) != 0) {
        fflush(stdout);
        fprintf(stderr, "Unhandled exception: %s: %s\n", _am_ex.type, _am_ex.message);
        return 1;
    }
    Tests_Program_Main((code_string*)argv);
    return code_exit_code;
}
