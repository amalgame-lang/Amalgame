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

typedef struct _App_Program App_Program;

App_Program* App_Program_new();
i64 App_Program_Clamp(i64 x, i64 lo, i64 hi);
code_string App_Program_Greet(code_string name);
void App_Program_Main(code_string* args);
struct _App_Program {
};

i64 App_Program_Clamp(i64 x, i64 lo, i64 hi);
code_string App_Program_Greet(code_string name);
void App_Program_Main(code_string* args);

App_Program* App_Program_new() {
    App_Program* self = (App_Program*) GC_MALLOC(sizeof(App_Program));
    return self;
}

i64 App_Program_Clamp(i64 x, i64 lo, i64 hi) {
    #line 7 "tests/samples/guard.am"
    if (!(x > lo)) {
        return lo;
    }
    #line 8 "tests/samples/guard.am"
    if (!(x < hi)) {
        return hi;
    }
    #line 9 "tests/samples/guard.am"
    return x;
}

code_string App_Program_Greet(code_string name) {
    #line 13 "tests/samples/guard.am"
    if (!(String_Length(name) > 0LL)) {
        return "Hello, stranger!";
    }
    #line 14 "tests/samples/guard.am"
    return code_string_concat((code_string_concat("Hello, ", name)), "!");
}

void App_Program_Main(code_string* args) {
    #line 18 "tests/samples/guard.am"
    Console_WriteLine(String_FromInt(App_Program_Clamp(5LL, 0LL, 10LL)));
    #line 19 "tests/samples/guard.am"
    Console_WriteLine(String_FromInt(App_Program_Clamp(0LL - 3LL, 0LL, 10LL)));
    #line 20 "tests/samples/guard.am"
    Console_WriteLine(String_FromInt(App_Program_Clamp(99LL, 0LL, 10LL)));
    #line 21 "tests/samples/guard.am"
    Console_WriteLine(App_Program_Greet("Bastien"));
    #line 22 "tests/samples/guard.am"
    Console_WriteLine(App_Program_Greet(""));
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
    App_Program_Main((code_string*)argv);
    return code_exit_code;
}
