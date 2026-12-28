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

typedef struct _MyApp_Program MyApp_Program;

MyApp_Program* MyApp_Program_new();
void MyApp_Program_Main(code_string* args);
struct _MyApp_Program {
};

void MyApp_Program_Main(code_string* args);

MyApp_Program* MyApp_Program_new() {
    MyApp_Program* self = (MyApp_Program*) GC_MALLOC(sizeof(MyApp_Program));
    return self;
}

void MyApp_Program_Main(code_string* args) {
    #line 7 "tests/samples/hello.am"
    code_string name = "World";
    #line 8 "tests/samples/hello.am"
    Console_WriteLine(code_string_concat(code_string_concat(code_string_concat("", "Hello "), (name ? name : "")), " !"));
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
    MyApp_Program_Main((code_string*)argv);
    return code_exit_code;
}
