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

typedef struct _Demo_Holder Demo_Holder;
typedef struct _Demo_Wrapper Demo_Wrapper;
typedef struct _Demo_Router Demo_Router;
typedef struct _Demo_WebApp Demo_WebApp;
typedef struct _Demo_Store Demo_Store;
typedef struct _Demo_Hub Demo_Hub;
typedef struct _Demo_Leaf Demo_Leaf;
typedef struct _Demo_Mid Demo_Mid;
typedef struct _Demo_Root Demo_Root;
typedef struct _Demo_Program Demo_Program;

Demo_Holder* Demo_Holder_new();
Demo_Wrapper* Demo_Wrapper_new();
Demo_Router* Demo_Router_new();
Demo_WebApp* Demo_WebApp_new();
Demo_Store* Demo_Store_new();
Demo_Hub* Demo_Hub_new();
Demo_Leaf* Demo_Leaf_new();
Demo_Mid* Demo_Mid_new();
Demo_Root* Demo_Root_new();
Demo_Program* Demo_Program_new();
code_string Demo_Leaf_Hit(Demo_Leaf* self);
i64 Demo_Leaf_Plus(Demo_Leaf* self, i64 a, i64 b);
code_string Demo_Root_ChainThis(Demo_Root* self);
i64 Demo_Root_ChainThisArgs(Demo_Root* self);
void Demo_Program_Main();
struct _Demo_Holder {
    AmalgameList* Vals;
};


Demo_Holder* Demo_Holder_new() {
    Demo_Holder* self = (Demo_Holder*) GC_MALLOC(sizeof(Demo_Holder));
    #line 16 "tests/samples/deep_member_chain.am"
    self->Vals = ({ AmalgameList* __ll = AmalgameList_new(); AmalgameList_add(__ll, AMALGAME_BOX(1LL)); AmalgameList_add(__ll, AMALGAME_BOX(2LL)); AmalgameList_add(__ll, AMALGAME_BOX(3LL)); __ll; });
    return self;
}

struct _Demo_Wrapper {
    Demo_Holder* Inner;
};


Demo_Wrapper* Demo_Wrapper_new() {
    Demo_Wrapper* self = (Demo_Wrapper*) GC_MALLOC(sizeof(Demo_Wrapper));
    #line 21 "tests/samples/deep_member_chain.am"
    self->Inner = Demo_Holder_new();
    return self;
}

struct _Demo_Router {
    AmalgameList* Routes;
};


Demo_Router* Demo_Router_new() {
    Demo_Router* self = (Demo_Router*) GC_MALLOC(sizeof(Demo_Router));
    #line 29 "tests/samples/deep_member_chain.am"
    self->Routes = ({ AmalgameList* __ll = AmalgameList_new(); AmalgameList_add(__ll, AMALGAME_BOX(1LL)); AmalgameList_add(__ll, AMALGAME_BOX(2LL)); AmalgameList_add(__ll, AMALGAME_BOX(3LL)); AmalgameList_add(__ll, AMALGAME_BOX(4LL)); __ll; });
    return self;
}

struct _Demo_WebApp {
    Demo_Router* Routes;
};


Demo_WebApp* Demo_WebApp_new() {
    Demo_WebApp* self = (Demo_WebApp*) GC_MALLOC(sizeof(Demo_WebApp));
    #line 33 "tests/samples/deep_member_chain.am"
    self->Routes = Demo_Router_new();
    return self;
}

struct _Demo_Store {
    AmalgameMap* Items;
};


Demo_Store* Demo_Store_new() {
    Demo_Store* self = (Demo_Store*) GC_MALLOC(sizeof(Demo_Store));
    #line 40 "tests/samples/deep_member_chain.am"
    self->Items = AmalgameMap_new();
    #line 41 "tests/samples/deep_member_chain.am"
    AmalgameMap_set(self->Items, "a", AMALGAME_BOX(10LL));
    return self;
}

struct _Demo_Hub {
    Demo_Store* Backend;
};


Demo_Hub* Demo_Hub_new() {
    Demo_Hub* self = (Demo_Hub*) GC_MALLOC(sizeof(Demo_Hub));
    #line 46 "tests/samples/deep_member_chain.am"
    self->Backend = Demo_Store_new();
    return self;
}

struct _Demo_Leaf {
};

code_string Demo_Leaf_Hit(Demo_Leaf* self);
i64 Demo_Leaf_Plus(Demo_Leaf* self, i64 a, i64 b);

Demo_Leaf* Demo_Leaf_new() {
    Demo_Leaf* self = (Demo_Leaf*) GC_MALLOC(sizeof(Demo_Leaf));
    return self;
}

code_string Demo_Leaf_Hit(Demo_Leaf* self) {
    #line 58 "tests/samples/deep_member_chain.am"
    return "hit";
}

i64 Demo_Leaf_Plus(Demo_Leaf* self, i64 a, i64 b) {
    #line 59 "tests/samples/deep_member_chain.am"
    return a + b;
}

struct _Demo_Mid {
    Demo_Leaf* L;
};


Demo_Mid* Demo_Mid_new() {
    Demo_Mid* self = (Demo_Mid*) GC_MALLOC(sizeof(Demo_Mid));
    #line 63 "tests/samples/deep_member_chain.am"
    self->L = Demo_Leaf_new();
    return self;
}

struct _Demo_Root {
    Demo_Mid* M;
};

code_string Demo_Root_ChainThis(Demo_Root* self);
i64 Demo_Root_ChainThisArgs(Demo_Root* self);

Demo_Root* Demo_Root_new() {
    Demo_Root* self = (Demo_Root*) GC_MALLOC(sizeof(Demo_Root));
    #line 67 "tests/samples/deep_member_chain.am"
    self->M = Demo_Mid_new();
    return self;
}

code_string Demo_Root_ChainThis(Demo_Root* self) {
    #line 69 "tests/samples/deep_member_chain.am"
    return Demo_Leaf_Hit(self->M->L);
}

i64 Demo_Root_ChainThisArgs(Demo_Root* self) {
    #line 71 "tests/samples/deep_member_chain.am"
    return Demo_Leaf_Plus(self->M->L, 2LL, 3LL);
}

struct _Demo_Program {
};

void Demo_Program_Main();

Demo_Program* Demo_Program_new() {
    Demo_Program* self = (Demo_Program*) GC_MALLOC(sizeof(Demo_Program));
    return self;
}

void Demo_Program_Main() {
    #line 77 "tests/samples/deep_member_chain.am"
    Demo_Wrapper* w = Demo_Wrapper_new();
    #line 78 "tests/samples/deep_member_chain.am"
    if (AmalgameList_count(w->Inner->Vals) == 3LL) {
        #line 79 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep list distinct names");
    } else {
        #line 81 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep list distinct names");
    }
    #line 86 "tests/samples/deep_member_chain.am"
    Demo_WebApp* app = Demo_WebApp_new();
    #line 87 "tests/samples/deep_member_chain.am"
    if (AmalgameList_count(app->Routes->Routes) == 4LL) {
        #line 88 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep list identical names");
    } else {
        #line 90 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep list identical names");
    }
    #line 95 "tests/samples/deep_member_chain.am"
    Demo_Hub* h = Demo_Hub_new();
    #line 96 "tests/samples/deep_member_chain.am"
    if (AmalgameMap_has(h->Backend->Items, "a") && ((void*)AmalgameMap_get(h->Backend->Items, "a") == 10LL)) {
        #line 97 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep map chain");
    } else {
        #line 99 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep map chain");
    }
    #line 103 "tests/samples/deep_member_chain.am"
    Demo_Root* r = Demo_Root_new();
    #line 104 "tests/samples/deep_member_chain.am"
    if (code_string_equals(Demo_Root_ChainThis(r), "hit")) {
        #line 105 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep chain this.A.B.method()");
    } else {
        #line 107 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep chain this.A.B.method()");
    }
    #line 109 "tests/samples/deep_member_chain.am"
    if (Demo_Root_ChainThisArgs(r) == 5LL) {
        #line 110 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep chain this.A.B.method(args)");
    } else {
        #line 112 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep chain this.A.B.method(args)");
    }
    #line 116 "tests/samples/deep_member_chain.am"
    Demo_Root* rt = Demo_Root_new();
    #line 117 "tests/samples/deep_member_chain.am"
    if (code_string_equals(Demo_Leaf_Hit(rt->M->L), "hit")) {
        #line 118 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[PASS] deep chain ident.A.B.method()");
    } else {
        #line 120 "tests/samples/deep_member_chain.am"
        Console_WriteLine("[FAIL] deep chain ident.A.B.method()");
    }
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
    Demo_Program_Main();
    return code_exit_code;
}
