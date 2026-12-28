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

typedef enum _Tests_Direction Tests_Direction;
typedef enum _Tests_Season Tests_Season;
typedef struct _Tests_Program Tests_Program;

Tests_Program* Tests_Program_new();
code_string Tests_Program_DirectionName(Tests_Direction d);
code_bool Tests_Program_IsWarm(Tests_Season s);
void Tests_Program_Main(code_string* args);
enum _Tests_Direction {
    Tests_Direction_North,
    Tests_Direction_South,
    Tests_Direction_East,
    Tests_Direction_West
};

enum _Tests_Season {
    Tests_Season_Spring,
    Tests_Season_Summer,
    Tests_Season_Autumn,
    Tests_Season_Winter
};

struct _Tests_Program {
};

code_string Tests_Program_DirectionName(Tests_Direction d);
code_bool Tests_Program_IsWarm(Tests_Season s);
void Tests_Program_Main(code_string* args);

Tests_Program* Tests_Program_new() {
    Tests_Program* self = (Tests_Program*) GC_MALLOC(sizeof(Tests_Program));
    return self;
}

code_string Tests_Program_DirectionName(Tests_Direction d) {
    #line 13 "tests/samples/enums.am"
    { /* match d */
        if (d == Tests_Direction_North) {
            #line 14 "tests/samples/enums.am"
            return "North";
        } else if (d == Tests_Direction_South) {
            #line 15 "tests/samples/enums.am"
            return "South";
        } else if (d == Tests_Direction_East) {
            #line 16 "tests/samples/enums.am"
            return "East";
        } else if (d == Tests_Direction_West) {
            #line 17 "tests/samples/enums.am"
            return "West";
        } else {
            #line 18 "tests/samples/enums.am"
            return "Unknown";
        }
    }
    #line 20 "tests/samples/enums.am"
    return "Unknown";
}

code_bool Tests_Program_IsWarm(Tests_Season s) {
    #line 24 "tests/samples/enums.am"
    { /* match s */
        if (s == Tests_Season_Spring) {
            #line 25 "tests/samples/enums.am"
            return 1;
        } else if (s == Tests_Season_Summer) {
            #line 26 "tests/samples/enums.am"
            return 1;
        } else {
            #line 27 "tests/samples/enums.am"
            return 0;
        }
    }
    #line 29 "tests/samples/enums.am"
    return 0;
}

void Tests_Program_Main(code_string* args) {
    #line 33 "tests/samples/enums.am"
    Tests_Direction d = Tests_Direction_North;
    #line 34 "tests/samples/enums.am"
    code_string name = Tests_Program_DirectionName(d);
    #line 35 "tests/samples/enums.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Direction: "), (name ? name : "")));
    #line 37 "tests/samples/enums.am"
    Tests_Season s1 = Tests_Season_Summer;
    #line 38 "tests/samples/enums.am"
    Tests_Season s2 = Tests_Season_Winter;
    #line 39 "tests/samples/enums.am"
    code_bool w1 = Tests_Program_IsWarm(s1);
    #line 40 "tests/samples/enums.am"
    code_bool w2 = Tests_Program_IsWarm(s2);
    #line 41 "tests/samples/enums.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Summer warm: "), (w1 ? "true" : "false")));
    #line 42 "tests/samples/enums.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "Winter warm: "), (w2 ? "true" : "false")));
    #line 45 "tests/samples/enums.am"
    code_bool isNorth = d == Tests_Direction_North;
    #line 46 "tests/samples/enums.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "isNorth: "), (isNorth ? "true" : "false")));
    #line 49 "tests/samples/enums.am"
    code_string s = Tests_Program_DirectionName(Tests_Direction_East);
    #line 50 "tests/samples/enums.am"
    Console_WriteLine(code_string_concat(code_string_concat("", "East: "), (s ? s : "")));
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
