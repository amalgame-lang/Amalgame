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
    #line 5 "tests/samples/if_expr.am"
    i64 x = 10LL;
    #line 8 "tests/samples/if_expr.am"
    code_string label = (x > 5LL ? "big" : "small");
    #line 9 "tests/samples/if_expr.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "label: "), (label ? label : "")));
    #line 12 "tests/samples/if_expr.am"
    i64 score = 75LL;
    #line 13 "tests/samples/if_expr.am"
    code_string grade = (score >= 90LL ? "A" : (score >= 80LL ? "B" : (score >= 70LL ? "C" : "F")));
    #line 14 "tests/samples/if_expr.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "grade: "), (grade ? grade : "")));
    #line 17 "tests/samples/if_expr.am"
    i64 bigger = (x > 3LL ? x : 3LL);
    #line 18 "tests/samples/if_expr.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "bigger: "), String_FromInt(bigger)));
    #line 21 "tests/samples/if_expr.am"
    code_bool isAdult = (x >= 18LL ? 1 : 0);
    #line 22 "tests/samples/if_expr.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "adult: "), (isAdult ? "true" : "false")));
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
