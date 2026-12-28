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

typedef struct _Tests_Counter Tests_Counter;
typedef struct _Tests_Program Tests_Program;

Tests_Counter* Tests_Counter_new(i64 start);
Tests_Program* Tests_Program_new();
void Tests_Counter_Increment(Tests_Counter* self);
void Tests_Counter_Add(Tests_Counter* self, i64 n);
code_string Tests_Counter_Report(Tests_Counter* self);
i64 Tests_Program_Apply(i64 x, i64 delta);
i64 Tests_Program_Clamp(i64 value, i64 min, i64 max);
void Tests_Program_Main(code_string* args);
struct _Tests_Counter {
    i64 Value;
};

void Tests_Counter_Increment(Tests_Counter* self);
void Tests_Counter_Add(Tests_Counter* self, i64 n);
code_string Tests_Counter_Report(Tests_Counter* self);

Tests_Counter* Tests_Counter_new(i64 start) {
    Tests_Counter* self = (Tests_Counter*) GC_MALLOC(sizeof(Tests_Counter));
    #line 7 "tests/samples/closures.am"
    self->Value = start;
    return self;
}

void Tests_Counter_Increment(Tests_Counter* self) {
    #line 11 "tests/samples/closures.am"
    self->Value = (self->Value + 1LL);
}

void Tests_Counter_Add(Tests_Counter* self, i64 n) {
    #line 15 "tests/samples/closures.am"
    self->Value = (self->Value + n);
}

code_string Tests_Counter_Report(Tests_Counter* self) {
    #line 19 "tests/samples/closures.am"
    return code_string_concat(code_string_concat("", "Counter = "), String_FromInt(self->Value));
}

struct _Tests_Program {
};

i64 Tests_Program_Apply(i64 x, i64 delta);
i64 Tests_Program_Clamp(i64 value, i64 min, i64 max);
void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

i64 Tests_Program_Apply(i64 x, i64 delta) {
    #line 25 "tests/samples/closures.am"
    return x + delta;
}

i64 Tests_Program_Clamp(i64 value, i64 min, i64 max) {
    #line 29 "tests/samples/closures.am"
    if (value < min) {
        #line 30 "tests/samples/closures.am"
        return min;
    }
    #line 32 "tests/samples/closures.am"
    if (value > max) {
        #line 33 "tests/samples/closures.am"
        return max;
    }
    #line 35 "tests/samples/closures.am"
    return value;
}

void Tests_Program_Main(code_string* args) {
    #line 39 "tests/samples/closures.am"
    Tests_Counter* c = Tests_Counter_new(0LL);
    #line 41 "tests/samples/closures.am"
    Tests_Counter_Increment(c);
    #line 42 "tests/samples/closures.am"
    Tests_Counter_Increment(c);
    #line 43 "tests/samples/closures.am"
    Tests_Counter_Add(c, 8LL);
    #line 44 "tests/samples/closures.am"
    Console_WriteLine(Tests_Counter_Report(c));
    #line 46 "tests/samples/closures.am"
    i64 v1 = Tests_Program_Apply(5LL, 3LL);
    #line 47 "tests/samples/closures.am"
    i64 v2 = Tests_Program_Apply(v1, -2LL);
    #line 48 "tests/samples/closures.am"
    Console_WriteLine(code_string_concat(code_string_concat(code_string_concat(code_string_concat("", "Apply: "), String_FromInt(v1)), " to "), String_FromInt(v2)));
    #line 50 "tests/samples/closures.am"
    i64 clamped = Tests_Program_Clamp(150LL, 0LL, 100LL);
    #line 51 "tests/samples/closures.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Clamp(150, 0, 100) = "), String_FromInt(clamped)));
    #line 53 "tests/samples/closures.am"
    i64 inner = Tests_Program_Clamp(200LL, 0LL, 100LL);
    #line 54 "tests/samples/closures.am"
    i64 outer = Tests_Program_Apply(10LL, 5LL);
    #line 55 "tests/samples/closures.am"
    i64 result = Tests_Program_Apply(inner, outer);
    #line 56 "tests/samples/closures.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Nested: "), String_FromInt(result)));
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
