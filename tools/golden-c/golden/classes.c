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

typedef struct _Tests_Animal Tests_Animal;
typedef struct _Tests_Program Tests_Program;

Tests_Animal* Tests_Animal_new(code_string name, i64 age);
Tests_Program* Tests_Program_new();
void Tests_Animal_Speak(Tests_Animal* self);
code_string Tests_Animal_Describe(Tests_Animal* self);
void Tests_Program_Main(code_string* args);
struct _Tests_Animal {
    code_string Name;
    i64 Age;
};

void Tests_Animal_Speak(Tests_Animal* self);
code_string Tests_Animal_Describe(Tests_Animal* self);

Tests_Animal* Tests_Animal_new(code_string name, i64 age) {
    Tests_Animal* self = (Tests_Animal*) GC_MALLOC(sizeof(Tests_Animal));
    #line 8 "tests/samples/classes.am"
    self->Name = name;
    #line 9 "tests/samples/classes.am"
    self->Age = age;
    return self;
}

void Tests_Animal_Speak(Tests_Animal* self) {
    #line 13 "tests/samples/classes.am"
    Console_WriteLine(code_string_concat(code_string_concat("", (self->Name ? self->Name : "")), " says hello!"));
}

code_string Tests_Animal_Describe(Tests_Animal* self) {
    #line 17 "tests/samples/classes.am"
    return code_string_concat(code_string_concat(code_string_concat(code_string_concat("", (self->Name ? self->Name : "")), " is "), String_FromInt(self->Age)), " years old");
}

struct _Tests_Program {
};

void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

void Tests_Program_Main(code_string* args) {
    #line 23 "tests/samples/classes.am"
    Tests_Animal* cat = Tests_Animal_new("Cat", 3LL);
    #line 24 "tests/samples/classes.am"
    Tests_Animal* dog = Tests_Animal_new("Dog", 5LL);
    #line 26 "tests/samples/classes.am"
    Tests_Animal_Speak(cat);
    #line 27 "tests/samples/classes.am"
    Tests_Animal_Speak(dog);
    #line 29 "tests/samples/classes.am"
    code_string desc = Tests_Animal_Describe(cat);
    #line 30 "tests/samples/classes.am"
    Console_WriteLine(desc);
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
