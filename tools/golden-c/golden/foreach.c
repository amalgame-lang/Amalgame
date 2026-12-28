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
    #line 8 "tests/samples/foreach.am"
    i64 sum = 0LL;
    #line 9 "tests/samples/foreach.am"
    for (i64 i = 0LL; i < 5LL; i++) {
        #line 10 "tests/samples/foreach.am"
        sum = (sum + i);
    }
    #line 12 "tests/samples/foreach.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "sum 0..5: "), String_FromInt(sum)));
    #line 15 "tests/samples/foreach.am"
    AmalgameList* list = AmalgameList_new();
    #line 16 "tests/samples/foreach.am"
    AmalgameList_add(list, AMALGAME_BOX(10LL));
    #line 17 "tests/samples/foreach.am"
    AmalgameList_add(list, AMALGAME_BOX(20LL));
    #line 18 "tests/samples/foreach.am"
    AmalgameList_add(list, AMALGAME_BOX(30LL));
    #line 20 "tests/samples/foreach.am"
    i64 total = 0LL;
    #line 21 "tests/samples/foreach.am"
    {
        AmalgameList* __it_item = list;
        i64 __len_item = AmalgameList_size(__it_item);
        for (i64 __idx_item = 0; __idx_item < __len_item; __idx_item++) {
            i64 item = (i64)(intptr_t)__it_item->data[__idx_item];
            #line 22 "tests/samples/foreach.am"
            total = (total + 1LL);
        }
    }
    #line 24 "tests/samples/foreach.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "list total: "), String_FromInt(total)));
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
