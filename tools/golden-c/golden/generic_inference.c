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
    #line 11 "tests/samples/generic_inference.am"
    AmalgameList* nums = AmalgameList_new();
    #line 12 "tests/samples/generic_inference.am"
    AmalgameList_add(nums, AMALGAME_BOX(10LL));
    #line 13 "tests/samples/generic_inference.am"
    AmalgameList_add(nums, AMALGAME_BOX(20LL));
    #line 14 "tests/samples/generic_inference.am"
    AmalgameList_add(nums, AMALGAME_BOX(30LL));
    #line 15 "tests/samples/generic_inference.am"
    i64 total = ((i64)(intptr_t)AmalgameList_get(nums, 0LL) + (i64)(intptr_t)AmalgameList_get(nums, 1LL)) + (i64)(intptr_t)AmalgameList_get(nums, 2LL);
    #line 16 "tests/samples/generic_inference.am"
    Console_WriteLine(code_string_concat_n(2, (code_string[]){"total: ", String_FromInt(total)}));
    #line 18 "tests/samples/generic_inference.am"
    AmalgameList* names = AmalgameList_new();
    #line 19 "tests/samples/generic_inference.am"
    AmalgameList_add(names, AMALGAME_BOX("Arthus"));
    #line 20 "tests/samples/generic_inference.am"
    AmalgameList_add(names, AMALGAME_BOX("Bastien"));
    #line 21 "tests/samples/generic_inference.am"
    code_string combined = ({ code_string __cat_1 = (code_string)AmalgameList_get(names, 0LL); code_string __cat_2 = (code_string)AmalgameList_get(names, 1LL); code_string_concat_n(3, (code_string[]){__cat_1, " et ", __cat_2}); });
    #line 22 "tests/samples/generic_inference.am"
    Console_WriteLine(code_string_concat_n(2, (code_string[]){"combined: ", (combined ? combined : "")}));
}


AM_EX_TOP_DEFINE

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
