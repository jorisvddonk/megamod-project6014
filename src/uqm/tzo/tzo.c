#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <time.h>
#include <math.h>
#include <string.h>
#include "thirdparty/json.h"
#include "thirdparty/hashmap.h"
#include "tzo.h"

void tzo_fail(TzoVM *vm, const char *message)
{
    size_t i;
    const char *src = message != NULL ? message : "VM error";

    if (vm == NULL)
        return;
    if (!vm->failed)
    {
        snprintf(vm->error, sizeof(vm->error), "%s", src);
        for (i = 0; vm->error[i] != '\0'; i++)
        {
            if (vm->error[i] == '\n' || vm->error[i] == '\r')
            {
                vm->error[i] = '\0';
                break;
            }
        }
    }
    vm->failed = true;
    vm->running = false;
}

static int vm_own_string(TzoVM *vm, char *str)
{
    if (vm == NULL || str == NULL)
        return 0;
    if (vm->ownedStringCount == vm->ownedStringCapacity)
    {
        unsigned newCapacity = vm->ownedStringCapacity
                ? vm->ownedStringCapacity * 2 : 64;
        char **grown = realloc(vm->ownedStrings,
                newCapacity * sizeof(*grown));
        if (grown == NULL)
            return 0;
        vm->ownedStrings = grown;
        vm->ownedStringCapacity = newCapacity;
    }
    vm->ownedStrings[vm->ownedStringCount++] = str;
    return 1;
}

char *tzo_strdup(TzoVM *vm, const char *str)
{
    char *copy = strdup(str != NULL ? str : "");
    if (copy == NULL)
        return NULL;
    if (!vm_own_string(vm, copy))
    {
        free(copy);
        return NULL;
    }
    return copy;
}

Value tzo_ownString(TzoVM *vm, char *str)
{
    if (str == NULL)
        return tzo_string(vm, "");
    if (!vm_own_string(vm, str))
    {
        free(str);
        return makeString("");
    }
    return makeString(str);
}

Value tzo_string(TzoVM *vm, const char *str)
{
    char *copy = tzo_strdup(vm, str);
    return makeString(copy != NULL ? copy : "");
}

Value makeString(char *str)
{
    Value value;
    if (str == NULL)
        str = "";
    value.type = String;
    value.string_value = str;
    value.number_value = 0;
    return value;
}

Value makeNumber(double val)
{
    Value value;
    value.type = Number;
    value.string_value = NULL;
    value.number_value = val;
    return value;
}

void _push(TzoVM *vm, Value val)
{
    if (vm == NULL || vm->failed)
        return;
    if (vm->stackSize >= TZO_MAX_STACK_SIZE)
    {
        tzo_fail(vm, "stack overflow");
        return;
    }
    vm->stack[vm->stackSize] = val;
    vm->stackSize += 1;
}

Value _top(TzoVM *vm)
{
    Value empty;
    if (vm == NULL || vm->stackSize <= 0)
    {
        tzo_fail(vm, "stack underflow");
        empty.type = Number;
        empty.string_value = NULL;
        empty.number_value = 0;
        return empty;
    }
    return vm->stack[vm->stackSize - 1];
}

Value _pop(TzoVM *vm)
{
    Value empty;
    Value val;

    if (vm == NULL || vm->stackSize <= 0)
    {
        tzo_fail(vm, "stack underflow");
        empty.type = Number;
        empty.string_value = NULL;
        empty.number_value = 0;
        return empty;
    }
    val = vm->stack[vm->stackSize - 1];
    vm->stackSize -= 1;
    return val;
}

Value _popS(TzoVM *vm)
{
    Value val = _pop(vm);
    if (val.type != String)
    {
        tzo_fail(vm, "operand must be a string");
        val.type = String;
        if (val.string_value == NULL)
            val.string_value = "";
    }
    return val;
}

double asInt_f(Value val)
{
    if (fabs(round(val.number_value) - val.number_value) <= 0.00001)
    {
        return round(val.number_value);
    }
    return val.number_value;
}

char *asString(Value val)
{
    static char buffers[8][320];
    static unsigned nextBuffer;
    char *buffer;

    if (val.type == String)
    {
        return val.string_value != NULL ? val.string_value : "";
    }
    nextBuffer = (nextBuffer + 1) % (sizeof(buffers) / sizeof(buffers[0]));
    buffer = buffers[nextBuffer];
    if (fabs(round(val.number_value) - val.number_value) <= 0.00001)
        snprintf(buffer, sizeof(buffers[0]), "%i", (int)val.number_value);
    else
        snprintf(buffer, sizeof(buffers[0]), "%f", val.number_value);
    return buffer;
}

void i_plus(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type != Number || b.type != Number)
    {
        throw("+: operands must be numbers\n");
    }
    _push(vm, makeNumber(a.number_value + b.number_value));
}

void i_min(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type != Number || b.type != Number)
    {
        throw("-: operands must be numbers\n");
    }
    _push(vm, makeNumber(a.number_value - b.number_value));
}

void i_mul(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type != Number || b.type != Number)
    {
        throw("*: operands must be numbers\n");
    }
    _push(vm, makeNumber(a.number_value * b.number_value));
}

void i_nop(TzoVM *vm)
{
}

void i_br_close(TzoVM *vm);

void i_br_open(TzoVM *vm)
{
    int i = 1;
    int pc = vm->ppc + 1;
    while (pc < vm->programSize)
    {
        if (vm->program[pc].type == invoke_function && vm->program[pc].function_pointer == &i_br_open)
        {
            i += 1;
        }
        else if (vm->program[pc].type == invoke_function && vm->program[pc].function_pointer == &i_br_close)
        {
            i -= 1;
            if (i == 0)
            {
                // found it!
                vm->ppc = pc;
                return;
            }
        }
        pc += 1;
    }
    tzo_fail(vm, "unmatched '{' block");
}

void i_br_close(TzoVM *vm)
{
    // nop
}

void i_pop(TzoVM *vm)
{
    _pop(vm);
}

void i_stdout(TzoVM *vm)
{
    if (vm->stackSize == 0)
    {
        printf("undefined");
        return;
    }
    Value a = _pop(vm);
    if (a.type == Number)
    {
        double f = a.number_value;
        if (f == (double)(long)f && fabs(f) < 1.0e15)
        {
            printf("%ld", (long)f);
        }
        else
        {
            printf("%g", f);
        }
    }
    else if (a.type == String)
    {
        printf("%s", a.string_value);
    }
}

void i_concat(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    char* aStr = asString(a);
    char* bStr = asString(b);
    size_t len1 = strlen(aStr), len2 = strlen(bStr);
    char *concat = (char*) malloc(len1 + len2 + 1);

    memcpy(concat, aStr, len1);
    memcpy(concat+len1, bStr, len2+1);

    _push(vm, tzo_ownString(vm, concat));
}

void i_rconcat(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    char* aStr = asString(a);
    char* bStr = asString(b);
    size_t len1 = strlen(aStr), len2 = strlen(bStr);
    char *concat = (char*) malloc(len1 + len2 + 1);

    memcpy(concat, bStr, len2);
    memcpy(concat+len2, aStr, len1+1);

    _push(vm, tzo_ownString(vm, concat));
}

void i_charCode(TzoVM *vm)
{
    Value a = _pop(vm);
    if (a.type != Number)
    {
        throw("charCode: operand must be a number\n");
    }
    unsigned cp = ((unsigned)(int)a.number_value) & 0xFFFFu;
    char *s = malloc(4 + 1);
    int len;
    if (cp <= 0x7F)
    {
        s[0] = (char)cp;
        len = 1;
    }
    else if (cp <= 0x7FF)
    {
        s[0] = (char)(0xC0 | (cp >> 6));
        s[1] = (char)(0x80 | (cp & 0x3F));
        len = 2;
    }
    else
    {
        s[0] = (char)(0xE0 | (cp >> 12));
        s[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        s[2] = (char)(0x80 | (cp & 0x3F));
        len = 3;
    }
    s[len] = '\0';
    _push(vm, tzo_ownString(vm, s));
}

void i_randInt(TzoVM *vm)
{
    Value a = _pop(vm);
    if (a.type != Number)
    {
        throw("randInt: operand must be a number\n");
    }
    double r = (double)rand() / (double)RAND_MAX;
    int i = (int)floor(r * (double)a.number_value);
    _push(vm, makeNumber((double)i));
}

void i_eq(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type != b.type)
    {
        _push(vm, makeNumber(0));
    }
    else if (a.type == String)
    {
        if (strcmp(a.string_value, b.string_value) == 0)
        {
            _push(vm, makeNumber(1));
        }
        else
        {
            _push(vm, makeNumber(0));
        }
    }
    else if (a.type == Number)
    {
        if (a.number_value == b.number_value)
        {
            _push(vm, makeNumber(1));
        }
        else
        {
            _push(vm, makeNumber(0));
        }
    }
}

void i_and(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type == Number && b.type == Number)
    {
        if (a.number_value == 0 || b.number_value == 0)
        {
            _push(vm, makeNumber(0));
            return;
        }
        else
        {
            _push(vm, makeNumber(1));
            return;
        }
    }
    _push(vm, makeNumber(0));
}

void i_dup(TzoVM *vm)
{
    Value a = _pop(vm);
    /* Values are copies and string pointers are VM-owned/borrowed, so
     * duplicating the struct does not need a new string allocation. */
    _push(vm, a);
    _push(vm, a);
}

void i_gt(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type == Number && b.type == Number)
    {
        if (a.number_value > b.number_value)
        {
            _push(vm, makeNumber(1));
            return;
        }
        else
        {
            _push(vm, makeNumber(0));
            return;
        }
    }
    _push(vm, makeNumber(0));
}

void i_lt(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type == Number && b.type == Number)
    {
        if (a.number_value < b.number_value)
        {
            _push(vm, makeNumber(1));
            return;
        }
        else
        {
            _push(vm, makeNumber(0));
            return;
        }
    }
    _push(vm, makeNumber(0));
}

void i_jgz(TzoVM *vm)
{
    Value a = _pop(vm);
    if (a.type != Number)
    {
        throw("jgz: value must be a number\n");
    }
    if (a.number_value > 0.0f)
    {
        vm->ppc += 1;
    }
}

void i_jz(TzoVM *vm)
{
    Value a = _pop(vm);
    if (a.type != Number)
    {
        throw("jz: value must be a number\n");
    }
    if (a.number_value == 0.0f)
    {
        vm->ppc += 1;
    }
}

void i_or(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (a.type == Number && b.type == Number)
    {
        if (a.number_value == 0 && b.number_value == 0)
        {
            _push(vm, makeNumber(0));
            return;
        }
        else
        {
            _push(vm, makeNumber(1));
            return;
        }
    }
    _push(vm, makeNumber(0));
}

void i_not(TzoVM *vm)
{
    Value a = _pop(vm);
    if (a.type == Number)
    {
        if (a.number_value == 0)
        {
            _push(vm, makeNumber(1));
            return;
        }
        else
        {
            _push(vm, makeNumber(0));
            return;
        }
    }
    _push(vm, makeNumber(0));
}

void i_ppc(TzoVM *vm)
{
    _push(vm, makeNumber((double)vm->ppc));
}

void i_stacksize(TzoVM *vm)
{
    _push(vm, makeNumber((double)vm->stackSize));
}

void i_pause(TzoVM *vm)
{
    vm->running = false;
}

void i_exit(TzoVM *vm)
{
    vm->running = false;
    vm->exited = true;
}

void i_goto(TzoVM *vm)
{
    Value a = _pop(vm);
    if (vm->failed)
        return;
    if (a.type == Number)
    {
        int i = (int)a.number_value;
        if (i < 0 || i > vm->programSize)
        {
            tzo_fail(vm, "goto: target program counter out of range");
            return;
        }
        vm->ppc = i - 1;
    }
    else if (a.type == String)
    {
        const char *target = a.string_value != NULL ? a.string_value : "";
        void *found = hashmap_get(&(vm->labelmap), target, strlen(target));
        int i;
        if (found == NULL)
        {
            char msg[200];
            snprintf(msg, sizeof(msg), "goto: unknown label '%s'", target);
            tzo_fail(vm, msg);
            return;
        }
        i = (int)(long)found - 1;
        if (i < 0 || i > vm->programSize)
        {
            tzo_fail(vm, "goto: label target out of range");
            return;
        }
        vm->ppc = i - 1;
    }
    else
    {
        throw("goto: target must be a string or number\n");
    }
}

void tzo_context_put(TzoVM *vm, const char *key, Value value)
{
    Value *slot;
    Value *old;
    char *keyCopy;

    if (vm == NULL || key == NULL)
        return;
    old = (Value *) hashmap_get(&(vm->context), key, strlen(key));
    slot = malloc(sizeof(*slot));
    if (slot == NULL)
        return;
    *slot = value;
    keyCopy = tzo_strdup(vm, key);
    if (keyCopy == NULL)
    {
        free(slot);
        return;
    }
    hashmap_put(&(vm->context), keyCopy, strlen(keyCopy), slot);
    if (old != NULL)
        free(old);
}

void i_setContext(TzoVM *vm)
{
    Value a = _pop(vm);
    Value b = _pop(vm);
    if (vm->failed)
        return;
    if (a.type != String)
    {
        throw("setContext: key must be a string\n");
    }
    char *key = a.string_value != NULL ? a.string_value : "";
    if (b.type == String)
    {
        const char *value = b.string_value != NULL ? b.string_value : "";
        tzo_context_put(vm, key, tzo_string(vm, value));
    }
    else if (b.type == Number)
    {
        tzo_context_put(vm, key, makeNumber(b.number_value));
    }
}

void i_getContext(TzoVM *vm)
{
    Value a = _pop(vm);
    if (vm->failed)
        return;
    if (a.type != String)
    {
        throw("getContext: key must be a string\n");
    }
    char *key = a.string_value != NULL ? a.string_value : "";
    Value *val = (Value *)hashmap_get(&(vm->context), key, strlen(key));
    if (val == NULL)
    {
        throw("getContext: key not found\n");
    }
    _push(vm, *val);
}

void i_hasContext(TzoVM *vm)
{
    Value a = _pop(vm);
    if (vm->failed)
        return;
    if (a.type != String)
    {
        throw("hasContext: key must be a string\n");
    }
    char *key = a.string_value != NULL ? a.string_value : "";
    void *const element = hashmap_get(&(vm->context), key, strlen(key));
    if (element == NULL)
    {
        _push(vm, makeNumber(0));
    }
    else
    {
        _push(vm, makeNumber(1));
    }
}

void i_delContext(TzoVM *vm)
{
    Value a = _pop(vm);
    if (vm->failed)
        return;
    if (a.type != String)
    {
        throw("delContext: key must be a string\n");
    }
    char *key = a.string_value != NULL ? a.string_value : "";
    Value *old = (Value *) hashmap_get(&(vm->context), key, strlen(key));
    hashmap_remove(&(vm->context), key, strlen(key));
    free(old);
}

struct json_value_s *loadFileGetJSON(TzoVM *vm, char *filename)
{
    FILE *f;
    if (vm == NULL)
        return NULL;
    f = fopen(filename, "rb");
    long fsize;
    char *inputjson;
    size_t got;
    struct json_value_s *root;

    if (f == NULL)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0)
    {
        fclose(f);
        return NULL;
    }
    fsize = ftell(f);
    if (fsize < 0 || fseek(f, 0, SEEK_SET) != 0)
    {
        fclose(f);
        return NULL;
    }

    inputjson = malloc((size_t) fsize + 1);
    if (inputjson == NULL)
    {
        fclose(f);
        return NULL;
    }
    got = fread(inputjson, 1, (size_t) fsize, f);
    fclose(f);
    if (got != (size_t) fsize)
    {
        free(inputjson);
        return NULL;
    }

    inputjson[fsize] = 0;
    /* json.h parses in place: strings in the returned tree point into
     * inputjson, so keep the buffer alive for the VM's lifetime. */
    if (!vm_own_string(vm, inputjson))
    {
        free(inputjson);
        return NULL;
    }
    root = json_parse(inputjson, strlen(inputjson));
    return root;
}

void initRuntime(TzoVM *vm)
{
    const unsigned initial_size = 128;
    if (0 != hashmap_create(initial_size, &(vm->labelmap)))
    {
        assert(("failed to create label hashmap", 0));
    }
    if (0 != hashmap_create(initial_size, &(vm->context)))
    {
        assert(("failed to create context hashmap", 0));
    }
    if (0 != hashmap_create(initial_size, &(vm->foreignFunctions)))
    {
        assert(("failed to create foreignFunctions hashmap", 0));
    }
}

void initLabelMapFromJSONObject(TzoVM *vm, struct json_object_s *obj)
{
    if (obj == NULL)
        return;
    for (struct json_object_element_s *s = obj->start; s != NULL; s = s->next)
    {
        const char *key = s->name->string;
        if (json_value_as_number(s->value) != NULL)
        {
            struct json_number_s *n = json_value_as_number(s->value);
            double f = strtod(n->number, NULL);
            int i = (int)f;
            hashmap_put(&(vm->labelmap), key, strlen(key), (void *)(long)(i + 1));
        }
    }
}

void initProgramListFromJSONArray(TzoVM *vm, struct json_array_s *array)
{
    int piPointer = 0;

    if (array == NULL)
    {
        tzo_fail(vm, "bytecode has no programList");
        return;
    }
    vm->program = malloc(array->length * sizeof(*vm->program));
    if (vm->program == NULL)
    {
        tzo_fail(vm, "out of memory loading program");
        return;
    }
    vm->programSize = array->length;
    for (struct json_array_element_s *elem = array->start; elem != NULL; elem = elem->next)
    {

        // set defaults:
        vm->program[piPointer].type = invoke_function;
        vm->program[piPointer].value = NULL;
        vm->program[piPointer].function_pointer = &i_nop;

        struct json_object_s *obj = json_value_as_object(elem->value);
        if (obj == NULL)
        {
            tzo_fail(vm, "malformed bytecode instruction");
            piPointer += 1;
            continue;
        }
        for (struct json_object_element_s *oe = obj->start; oe != NULL; oe = oe->next)
        {
            if (0 == strcmp(oe->name->string, "type"))
            {
                struct json_string_s *ts = json_value_as_string(oe->value);
                if (ts == NULL)
                    continue;
                if (0 == strcmp(ts->string, "push-number-instruction"))
                {
                    vm->program[piPointer].type = push_number;
                }
                if (0 == strcmp(ts->string, "push-string-instruction"))
                {
                    vm->program[piPointer].type = push_string;
                }
                if (0 == strcmp(ts->string, "invoke-function-instruction"))
                {
                    vm->program[piPointer].type = invoke_function;
                }
            }
            else if (0 == strcmp(oe->name->string, "label"))
            {
                struct json_string_s *ks = json_value_as_string(oe->value);
                if (ks != NULL)
                    hashmap_put(&(vm->labelmap), ks->string,
                            strlen(ks->string),
                            (void *)(long)(piPointer + 1));
            }
            else if (0 == strcmp(oe->name->string, "value"))
            {
                if (json_value_as_string(oe->value) != NULL)
                {
                    struct json_string_s *s = json_value_as_string(oe->value);
                    char *str = (char *)malloc((s->string_size + 1) * sizeof(*str));
                    Value *v = (Value *)malloc(sizeof(*v));
                    if (str != NULL && v != NULL
                            && str != NULL && s->string != NULL)
                    {
                        strncpy(str, s->string, s->string_size);
                        str[s->string_size] = 0;
                    }
                    if (str != NULL && v != NULL && vm_own_string(vm, str))
                    {
                        *v = makeString(str);
                        vm->program[piPointer].value = v;
                    }
                    else
                    {
                        free(str);
                        free(v);
                    }
                }
                if (json_value_as_number(oe->value) != NULL)
                {
                    Value *v = (Value *)malloc(sizeof(*v));
                    if (v != NULL)
                    {
                        *v = makeNumber(atof(
                                json_value_as_number(oe->value)->number));
                        vm->program[piPointer].value = v;
                    }
                }
            }
            else if (0 == strcmp(oe->name->string, "functionName"))
            {
                struct json_string_s *fns = json_value_as_string(oe->value);
                void *element;
                int builtinBound = 0;
                if (fns == NULL)
                    continue;
                bind_function(vm, "nop", &i_nop);
                bind_function(vm, "plus", &i_plus);
                bind_function(vm, "+", &i_plus);
                bind_function(vm, "min", &i_min);
                bind_function(vm, "-", &i_min);
                bind_function(vm, "mul", &i_mul);
                bind_function(vm, "*", &i_mul);
                bind_function(vm, "pop", &i_pop);
                bind_function(vm, "stdout", &i_stdout);
                bind_function(vm, "concat", &i_concat);
                bind_function(vm, "rconcat", &i_rconcat);
                bind_function(vm, "charCode", &i_charCode);
                bind_function(vm, "randInt", &i_randInt);
                bind_function(vm, "eq", &i_eq);
                bind_function(vm, "and", &i_and);
                bind_function(vm, "dup", &i_dup);
                bind_function(vm, "gt", &i_gt);
                bind_function(vm, "lt", &i_lt);
                bind_function(vm, "not", &i_not);
                bind_function(vm, "or", &i_or);
                bind_function(vm, "ppc", &i_ppc);
                bind_function(vm, "stacksize", &i_stacksize);
                bind_function(vm, "jz", &i_jz);
                bind_function(vm, "jgz", &i_jgz);
                bind_function(vm, "{", &i_br_open);
                bind_function(vm, "}", &i_br_close);
                bind_function(vm, "pause", &i_pause);
                bind_function(vm, "exit", &i_exit);
                bind_function(vm, "goto", &i_goto);
                bind_function(vm, "setContext", &i_setContext);
                bind_function(vm, "getContext", &i_getContext);
                bind_function(vm, "hasContext", &i_hasContext);
                bind_function(vm, "delContext", &i_delContext);

                if (!builtinBound)
                {
                    element = hashmap_get(&(vm->foreignFunctions), fns->string, strlen(fns->string));
                    if (element != NULL)
                    {
                        vm->program[piPointer].function_pointer = element;
                    }
                    else if (fns->string[0] != '_')
                    {
                        char msg[200];
                        snprintf(msg, sizeof(msg), "unknown function '%s'", fns->string);
                        tzo_fail(vm, msg);
                    }
                }
            }
        }
        piPointer += 1;
    }
}

void step(TzoVM *vm)
{
    if (vm == NULL || vm->failed)
        return;
    if (vm->ppc < 0 || vm->ppc >= vm->programSize)
    {
        tzo_fail(vm, "program counter out of range");
        return;
    }
    if (vm->program[vm->ppc].type == push_string)
    {
        if (vm->program[vm->ppc].value == NULL)
        {
            tzo_fail(vm, "push-string without a value");
            return;
        }
        _push(vm, makeString(vm->program[vm->ppc].value->string_value));
    }
    if (vm->program[vm->ppc].type == push_number)
    {
        if (vm->program[vm->ppc].value == NULL)
        {
            tzo_fail(vm, "push-number without a value");
            return;
        }
        _push(vm, makeNumber(vm->program[vm->ppc].value->number_value));
    }
    if (vm->program[vm->ppc].type == invoke_function)
    {
        if (vm->program[vm->ppc].function_pointer == NULL)
        {
            tzo_fail(vm, "instruction has no function");
            return;
        }
        vm->program[vm->ppc].function_pointer(vm);
    }
    if (vm->failed)
        return;
    vm->ppc = vm->ppc + 1;
    if (vm->ppc < -1 || vm->ppc > vm->programSize)
    {
        tzo_fail(vm, "program counter out of range");
    }
}

void run(TzoVM *vm)
{
    int budget = 1000000;

    if (vm == NULL)
        return;
    vm->running = true;
    while (vm->running && !vm->failed && vm->ppc >= 0 && vm->ppc < vm->programSize)
    {
        step(vm);
        if (--budget <= 0)
        {
            tzo_fail(vm, "instruction budget exceeded (infinite loop?)");
            break;
        }
    }
    vm->running = false;
}

void registerForeignFunction(TzoVM *vm, char *name, void *func)
{
    char *copy;
    if (vm == NULL || name == NULL)
        return;
    copy = tzo_strdup(vm, name);
    if (copy != NULL)
        hashmap_put(&(vm->foreignFunctions), copy, strlen(copy), func);
}

void tzo_pause(TzoVM *vm)
{
    i_pause(vm);
}

void resume(TzoVM *vm)
{
    vm->running = true;
}

TzoVM *createTzoVM()
{
    TzoVM *vm = malloc(sizeof(*vm));
    if (vm == NULL)
        return NULL;
    memset(vm, 0, sizeof(*vm));
    vm->stack = malloc(TZO_MAX_STACK_SIZE * sizeof(*vm->stack));
    vm->stackSize = 0;
    vm->program = NULL;
    vm->programSize = 0;
    return vm;
}
static int
freeContextValue (void *const context, struct hashmap_element_s *const e)
{
    Value *v = (Value *) e->data;
    (void) context;
    free (v);
    return -1;
}

void
destroyTzoVM (TzoVM *vm)
{
    unsigned i;

    if (vm == NULL)
        return;

    if (vm->program != NULL) {
        for (i = 0; i < (unsigned) vm->programSize; i++) {
            free (vm->program[i].value);
        }
        free (vm->program);
    }

    if (vm->stack != NULL)
        free (vm->stack);

    /* Free context value structs; their strings live in ownedStrings. */
    hashmap_iterate_pairs (&vm->context, freeContextValue, NULL);

    hashmap_destroy (&vm->labelmap);
    hashmap_destroy (&vm->context);
    hashmap_destroy (&vm->foreignFunctions);

    for (i = 0; i < vm->ownedStringCount; i++)
        free (vm->ownedStrings[i]);
    free (vm->ownedStrings);

    free (vm);
}
