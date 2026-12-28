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

typedef struct _Tests_Shape Tests_Shape;
typedef struct _Tests_Circle Tests_Circle;
typedef struct _Tests_Rectangle Tests_Rectangle;
typedef struct _Tests_Program Tests_Program;

Tests_Shape* Tests_Shape_new(code_string name);
Tests_Circle* Tests_Circle_new(code_string name, double radius);
Tests_Rectangle* Tests_Rectangle_new(code_string name, double width, double height);
Tests_Program* Tests_Program_new();
code_string Tests_Shape_Describe(Tests_Shape* self);
double Tests_Circle_Area(Tests_Circle* self);
code_string Tests_Circle_Describe(Tests_Circle* self);
double Tests_Rectangle_Area(Tests_Rectangle* self);
code_string Tests_Rectangle_Describe(Tests_Rectangle* self);
void Tests_Program_Main(code_string* args);
struct Tests_Shape__vt {
    code_string (*Describe)(void* self);
};
code_string Tests_Shape_Describe__vthunk(void* self);
static inline code_string Tests_Shape_Describe__vcall(Tests_Shape* self) { return ((const struct Tests_Shape__vt*)(*(const void* const*)self))->Describe(self); }

struct Tests_Circle__vt {
    code_string (*Describe)(void* self);
};
code_string Tests_Circle_Describe__vthunk(void* self);
static inline code_string Tests_Circle_Describe__vcall(Tests_Circle* self) { return ((const struct Tests_Circle__vt*)(*(const void* const*)self))->Describe(self); }

struct Tests_Rectangle__vt {
    code_string (*Describe)(void* self);
};
code_string Tests_Rectangle_Describe__vthunk(void* self);
static inline code_string Tests_Rectangle_Describe__vcall(Tests_Rectangle* self) { return ((const struct Tests_Rectangle__vt*)(*(const void* const*)self))->Describe(self); }

struct _Tests_Shape {
    const void* __amc_vt;
    code_string Name;
};

code_string Tests_Shape_Describe(Tests_Shape* self);

code_string Tests_Shape_Describe__vthunk(void* self) { return Tests_Shape_Describe((Tests_Shape*)self); }
static const struct Tests_Shape__vt Tests_Shape__vtbl = { Tests_Shape_Describe__vthunk };

Tests_Shape* Tests_Shape_new(code_string name) {
    Tests_Shape* self = (Tests_Shape*) GC_MALLOC(sizeof(Tests_Shape));
    self->__amc_vt = &Tests_Shape__vtbl;
    #line 7 "tests/samples/inheritance.am"
    self->Name = name;
    return self;
}

code_string Tests_Shape_Describe(Tests_Shape* self) {
    #line 11 "tests/samples/inheritance.am"
    return code_string_concat(code_string_concat("", "Shape: "), (self->Name ? self->Name : ""));
}

struct _Tests_Circle {
    const void* __amc_vt;
    code_string Name;
    double Radius;
};

double Tests_Circle_Area(Tests_Circle* self);
code_string Tests_Circle_Describe(Tests_Circle* self);

code_string Tests_Circle_Describe__vthunk(void* self) { return Tests_Circle_Describe((Tests_Circle*)self); }
static const struct Tests_Circle__vt Tests_Circle__vtbl = { Tests_Circle_Describe__vthunk };

Tests_Circle* Tests_Circle_new(code_string name, double radius) {
    Tests_Circle* self = (Tests_Circle*) GC_MALLOC(sizeof(Tests_Circle));
    self->__amc_vt = &Tests_Circle__vtbl;
    #line 19 "tests/samples/inheritance.am"
    self->Name = name;
    #line 20 "tests/samples/inheritance.am"
    self->Radius = radius;
    return self;
}

double Tests_Circle_Area(Tests_Circle* self) {
    #line 24 "tests/samples/inheritance.am"
    return (3.14159 * self->Radius) * self->Radius;
}

code_string Tests_Circle_Describe(Tests_Circle* self) {
    #line 28 "tests/samples/inheritance.am"
    return code_string_concat(code_string_concat(code_string_concat(code_string_concat("", "Circle '"), (self->Name ? self->Name : "")), "' r="), String_FromFloat(self->Radius));
}

struct _Tests_Rectangle {
    const void* __amc_vt;
    code_string Name;
    double Width;
    double Height;
};

double Tests_Rectangle_Area(Tests_Rectangle* self);
code_string Tests_Rectangle_Describe(Tests_Rectangle* self);

code_string Tests_Rectangle_Describe__vthunk(void* self) { return Tests_Rectangle_Describe((Tests_Rectangle*)self); }
static const struct Tests_Rectangle__vt Tests_Rectangle__vtbl = { Tests_Rectangle_Describe__vthunk };

Tests_Rectangle* Tests_Rectangle_new(code_string name, double width, double height) {
    Tests_Rectangle* self = (Tests_Rectangle*) GC_MALLOC(sizeof(Tests_Rectangle));
    self->__amc_vt = &Tests_Rectangle__vtbl;
    #line 37 "tests/samples/inheritance.am"
    self->Name = name;
    #line 38 "tests/samples/inheritance.am"
    self->Width = width;
    #line 39 "tests/samples/inheritance.am"
    self->Height = height;
    return self;
}

double Tests_Rectangle_Area(Tests_Rectangle* self) {
    #line 43 "tests/samples/inheritance.am"
    return self->Width * self->Height;
}

code_string Tests_Rectangle_Describe(Tests_Rectangle* self) {
    #line 47 "tests/samples/inheritance.am"
    return code_string_concat(code_string_concat(code_string_concat(code_string_concat(code_string_concat(code_string_concat("", "Rectangle '"), (self->Name ? self->Name : "")), "' "), String_FromFloat(self->Width)), "x"), String_FromFloat(self->Height));
}

struct _Tests_Program {
};

void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

void Tests_Program_Main(code_string* args) {
    #line 53 "tests/samples/inheritance.am"
    Tests_Circle* c = Tests_Circle_new("Sun", 5.0);
    #line 54 "tests/samples/inheritance.am"
    Tests_Rectangle* r = Tests_Rectangle_new("Wall", 4.0, 6.0);
    #line 56 "tests/samples/inheritance.am"
    Console_WriteLine(Tests_Circle_Describe__vcall(c));
    #line 57 "tests/samples/inheritance.am"
    Console_WriteLine(Tests_Rectangle_Describe__vcall(r));
    #line 59 "tests/samples/inheritance.am"
    double ca = Tests_Circle_Area(c);
    #line 60 "tests/samples/inheritance.am"
    double ra = Tests_Rectangle_Area(r);
    #line 62 "tests/samples/inheritance.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Circle area: "), String_FromFloat(ca)));
    #line 63 "tests/samples/inheritance.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Rectangle area: "), String_FromFloat(ra)));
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
