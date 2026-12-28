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

typedef struct _Tests_Stack Tests_Stack;
typedef struct _Tests_Pair Tests_Pair;
typedef struct _Tests_Program Tests_Program;

Tests_Stack* Tests_Stack_new();
Tests_Pair* Tests_Pair_new(code_string first, i64 second);
Tests_Program* Tests_Program_new();
void Tests_Stack_Push(Tests_Stack* self, i64 value);
i64 Tests_Stack_Size(Tests_Stack* self);
code_string Tests_Pair_ToString(Tests_Pair* self);
i64 Tests_Program_Max(i64 a, i64 b);
code_string Tests_Program_Repeat(code_string s, i64 n);
void Tests_Program_Main(code_string* args);
struct _Tests_Stack {
    i64* Items;
    i64 Size;
};

void Tests_Stack_Push(Tests_Stack* self, i64 value);
i64 Tests_Stack_Size(Tests_Stack* self);

Tests_Stack* Tests_Stack_new() {
    Tests_Stack* self = (Tests_Stack*) GC_MALLOC(sizeof(Tests_Stack));
    #line 8 "tests/samples/generics.am"
    self->Size = 0LL;
    return self;
}

void Tests_Stack_Push(Tests_Stack* self, i64 value) {
    #line 12 "tests/samples/generics.am"
    self->Size = (self->Size + 1LL);
    #line 13 "tests/samples/generics.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Pushed: "), String_FromInt(value)));
}

i64 Tests_Stack_Size(Tests_Stack* self) {
    #line 17 "tests/samples/generics.am"
    return self->Size;
}

struct _Tests_Pair {
    code_string First;
    i64 Second;
};

code_string Tests_Pair_ToString(Tests_Pair* self);

Tests_Pair* Tests_Pair_new(code_string first, i64 second) {
    Tests_Pair* self = (Tests_Pair*) GC_MALLOC(sizeof(Tests_Pair));
    #line 26 "tests/samples/generics.am"
    self->First = first;
    #line 27 "tests/samples/generics.am"
    self->Second = second;
    return self;
}

code_string Tests_Pair_ToString(Tests_Pair* self) {
    #line 31 "tests/samples/generics.am"
    return code_string_concat(code_string_concat(code_string_concat(code_string_concat(code_string_concat("", "("), (self->First ? self->First : "")), ", "), String_FromInt(self->Second)), ")");
}

struct _Tests_Program {
};

i64 Tests_Program_Max(i64 a, i64 b);
code_string Tests_Program_Repeat(code_string s, i64 n);
void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

i64 Tests_Program_Max(i64 a, i64 b) {
    #line 37 "tests/samples/generics.am"
    if (a > b) {
        #line 38 "tests/samples/generics.am"
        return a;
    }
    #line 40 "tests/samples/generics.am"
    return b;
}

code_string Tests_Program_Repeat(code_string s, i64 n) {
    #line 44 "tests/samples/generics.am"
    code_string result = "";
    #line 45 "tests/samples/generics.am"
    i64 i = 0LL;
    #line 46 "tests/samples/generics.am"
    while (i < n) {
        #line 47 "tests/samples/generics.am"
        result = (code_string_concat(result, s));
        #line 48 "tests/samples/generics.am"
        i = (i + 1LL);
    }
    #line 50 "tests/samples/generics.am"
    return result;
}

void Tests_Program_Main(code_string* args) {
    #line 54 "tests/samples/generics.am"
    Tests_Pair* p1 = Tests_Pair_new("hello", 42LL);
    #line 55 "tests/samples/generics.am"
    Tests_Pair* p2 = Tests_Pair_new("world", 99LL);
    #line 57 "tests/samples/generics.am"
    Console_WriteLine(Tests_Pair_ToString(p1));
    #line 58 "tests/samples/generics.am"
    Console_WriteLine(Tests_Pair_ToString(p2));
    #line 60 "tests/samples/generics.am"
    i64 bigger = Tests_Program_Max(p1->Second, p2->Second);
    #line 61 "tests/samples/generics.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Max: "), String_FromInt(bigger)));
    #line 63 "tests/samples/generics.am"
    code_string rep = Tests_Program_Repeat("ab", 3LL);
    #line 64 "tests/samples/generics.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Repeat: "), (rep ? rep : "")));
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
