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
    #line 6 "tests/samples/control_flow.am"
    i64 score = 85LL;
    #line 7 "tests/samples/control_flow.am"
    if (score >= 90LL) {
        #line 8 "tests/samples/control_flow.am"
        Console_WriteLine("Grade: A");
    } else if (score >= 80LL) {
        #line 10 "tests/samples/control_flow.am"
        Console_WriteLine("Grade: B");
    } else if (score >= 70LL) {
        #line 12 "tests/samples/control_flow.am"
        Console_WriteLine("Grade: C");
    } else {
        #line 14 "tests/samples/control_flow.am"
        Console_WriteLine("Grade: F");
    }
    #line 18 "tests/samples/control_flow.am"
    i64 i = 0LL;
    #line 19 "tests/samples/control_flow.am"
    while (i < 3LL) {
        #line 20 "tests/samples/control_flow.am"
        Console_WriteLine(code_string_concat(code_string_concat("", "while: "), String_FromInt(i)));
        #line 21 "tests/samples/control_flow.am"
        i = (i + 1LL);
    }
    #line 25 "tests/samples/control_flow.am"
    for (i64 j = 0LL; j < 3LL; j++) {
        #line 26 "tests/samples/control_flow.am"
        Console_WriteLine(code_string_concat(code_string_concat("", "for: "), String_FromInt(j)));
    }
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
