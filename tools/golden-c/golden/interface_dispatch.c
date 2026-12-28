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

struct Tests_Speaker_itab;
typedef struct { const struct Tests_Speaker_itab* itab; void* data; } Tests_Speaker;
typedef struct _Tests_Dog Tests_Dog;
typedef struct _Tests_Cat Tests_Cat;
typedef struct _Tests_Program Tests_Program;

Tests_Dog* Tests_Dog_new();
Tests_Cat* Tests_Cat_new();
Tests_Program* Tests_Program_new();
code_string Tests_Dog_Say(Tests_Dog* self);
code_string Tests_Cat_Say(Tests_Cat* self);
static code_string Tests_Program_Ask(Tests_Speaker s);
void Tests_Program_Main(code_string* args);
struct Tests_Speaker_itab {
    code_string (*Say)(void* self);
};

struct _Tests_Dog {
};

code_string Tests_Dog_Say(Tests_Dog* self);

Tests_Dog* Tests_Dog_new() {
    Tests_Dog* self = (Tests_Dog*) GC_MALLOC(sizeof(Tests_Dog));
    return self;
}

code_string Tests_Dog_Say(Tests_Dog* self) {
    #line 15 "tests/samples/interface_dispatch.am"
    return "woof";
}

const struct Tests_Speaker_itab Tests_Dog__as__Tests_Speaker = { (code_string (*)(void* self)) Tests_Dog_Say };

struct _Tests_Cat {
};

code_string Tests_Cat_Say(Tests_Cat* self);

Tests_Cat* Tests_Cat_new() {
    Tests_Cat* self = (Tests_Cat*) GC_MALLOC(sizeof(Tests_Cat));
    return self;
}

code_string Tests_Cat_Say(Tests_Cat* self) {
    #line 19 "tests/samples/interface_dispatch.am"
    return "meow";
}

const struct Tests_Speaker_itab Tests_Cat__as__Tests_Speaker = { (code_string (*)(void* self)) Tests_Cat_Say };

struct _Tests_Program {
};

static code_string Tests_Program_Ask(Tests_Speaker s);
void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

static code_string Tests_Program_Ask(Tests_Speaker s) {
    #line 25 "tests/samples/interface_dispatch.am"
    return s.itab->Say(s.data);
}

void Tests_Program_Main(code_string* args) {
    #line 29 "tests/samples/interface_dispatch.am"
    Tests_Dog* d = Tests_Dog_new();
    #line 30 "tests/samples/interface_dispatch.am"
    Tests_Cat* c = Tests_Cat_new();
    #line 32 "tests/samples/interface_dispatch.am"
    Console_WriteLine(Tests_Program_Ask((Tests_Speaker){ &Tests_Dog__as__Tests_Speaker, (void*)(d) }));
    #line 33 "tests/samples/interface_dispatch.am"
    Console_WriteLine(Tests_Program_Ask((Tests_Speaker){ &Tests_Cat__as__Tests_Speaker, (void*)(c) }));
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
