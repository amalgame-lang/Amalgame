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

typedef struct _Tests_Point Tests_Point;
typedef struct _Tests_Player Tests_Player;
typedef struct _Tests_Program Tests_Program;

Tests_Point* Tests_Point_new(double X, double Y);
Tests_Player* Tests_Player_new(code_string Name, i64 Health, i64 Level);
Tests_Program* Tests_Program_new();
double Tests_Program_Distance(Tests_Point* a, Tests_Point* b);
code_bool Tests_Program_IsAlive(Tests_Player* p);
void Tests_Program_PrintPlayer(Tests_Player* p);
void Tests_Program_Main(code_string* args);
struct _Tests_Point {
    double X;
    double Y;
};


Tests_Point* Tests_Point_new(double X, double Y) {
    Tests_Point* self = (Tests_Point*) GC_MALLOC(sizeof(Tests_Point));
    self->X = X;
    self->Y = Y;
    return self;
}

struct _Tests_Player {
    code_string Name;
    i64 Health;
    i64 Level;
};


Tests_Player* Tests_Player_new(code_string Name, i64 Health, i64 Level) {
    Tests_Player* self = (Tests_Player*) GC_MALLOC(sizeof(Tests_Player));
    self->Name = Name;
    self->Health = Health;
    self->Level = Level;
    return self;
}

struct _Tests_Program {
};

double Tests_Program_Distance(Tests_Point* a, Tests_Point* b);
code_bool Tests_Program_IsAlive(Tests_Player* p);
void Tests_Program_PrintPlayer(Tests_Player* p);
void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

double Tests_Program_Distance(Tests_Point* a, Tests_Point* b) {
    #line 9 "tests/samples/data_classes.am"
    double dx = a->X - b->X;
    #line 10 "tests/samples/data_classes.am"
    double dy = a->Y - b->Y;
    #line 11 "tests/samples/data_classes.am"
    return (dx * dx) + (dy * dy);
}

code_bool Tests_Program_IsAlive(Tests_Player* p) {
    #line 15 "tests/samples/data_classes.am"
    return p->Health > 0LL;
}

void Tests_Program_PrintPlayer(Tests_Player* p) {
    #line 19 "tests/samples/data_classes.am"
    Console_WriteLine(code_string_concat(code_string_concat(code_string_concat(code_string_concat(code_string_concat(code_string_concat("", "Player: "), (p->Name ? p->Name : "")), " HP="), String_FromInt(p->Health)), " Lvl="), String_FromInt(p->Level)));
}

void Tests_Program_Main(code_string* args) {
    #line 23 "tests/samples/data_classes.am"
    Tests_Point* origin = Tests_Point_new(0.0, 0.0);
    #line 24 "tests/samples/data_classes.am"
    Tests_Point* target = Tests_Point_new(3.0, 4.0);
    #line 26 "tests/samples/data_classes.am"
    double dist = Tests_Program_Distance(origin, target);
    #line 27 "tests/samples/data_classes.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Distance squared: "), String_FromFloat(dist)));
    #line 29 "tests/samples/data_classes.am"
    Tests_Player* hero = Tests_Player_new("Arthus", 100LL, 42LL);
    #line 30 "tests/samples/data_classes.am"
    Tests_Player* fallen = Tests_Player_new("Ghost", 0LL, 10LL);
    #line 32 "tests/samples/data_classes.am"
    Tests_Program_PrintPlayer(hero);
    #line 33 "tests/samples/data_classes.am"
    Tests_Program_PrintPlayer(fallen);
    #line 35 "tests/samples/data_classes.am"
    code_bool alive = Tests_Program_IsAlive(hero);
    #line 36 "tests/samples/data_classes.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Arthus alive: "), (alive ? "true" : "false")));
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
