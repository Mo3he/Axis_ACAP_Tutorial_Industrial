# Exercise: 03-opcua-server

This is the lesson's app with 6 pieces taken out. Fill in each TODO, then build and install it as in the lesson. The [lesson](../README.md#build-it-yourself) explains each step; the finished code is in [../app](../app).

1. `app/main.cpp`: Add the variable with UA_Server_addVariableNode(): its node id node(app, name), its parent node(app, "Camera"), the reference HasComponent, the browse name UA_QUALIFIEDNAME(app.ns, ...) of name, the type BaseDataVariableType, and attributes.

   <details><summary>Hint</summary>

   Most of these come from UA_NODEID_NUMERIC(0, UA_NS0ID_...), the standard nodes in namespace 0. The last two arguments can be nullptr: no type definition context and no new node id back.

   </details>

2. `app/main.cpp`: Put value in a UA_Variant with UA_Variant_setScalar() and write it to the variable node(app, name) with UA_Server_writeValue(), which copies it.

   <details><summary>Hint</summary>

   UA_Variant_setScalar() wraps value without copying it, so it doesn't free it either. value is const: cast that away with const_cast, as UA_Variant_setScalar() wants a void*.

   </details>

3. `app/main.cpp`: Refuse a write that isn't one Int32 with UA_STATUSCODE_BADTYPEMISMATCH: check value->hasValue and UA_Variant_hasScalarType().

   <details><summary>Hint</summary>

   UA_Variant_hasScalarType() takes the variant (value->value) and a type from UA_TYPES. Without hasValue there is nothing to check.

   </details>

4. `app/main.cpp`: Refuse a limit below 0 or above 150 °C with UA_STATUSCODE_BADOUTOFRANGE: the client sees why.

   <details><summary>Hint</summary>

   degrees already holds the number the client wrote. Return before anything changes, so a refused write leaves the limit as it was.

   </details>

5. `app/main.cpp`: Give the server its turn with UA_Server_run_iterate(), without waiting (false): it accepts connections and answers requests.

   <details><summary>Hint</summary>

   It handles what is waiting and returns at once; the main loop calls on_iterate() again every 50 ms.

   </details>

6. `app/main.cpp`: Write the four readings into their variables with set_value(), each with its type: UA_TYPES_DOUBLE, UA_TYPES_DOUBLE, UA_TYPES_UINT32 and UA_TYPES_BOOLEAN.

   <details><summary>Hint</summary>

   set_value() takes the app, the variable's name, a pointer into UA_TYPES and a pointer to the value.

   </details>


To compare your files with the lesson's, run `./check.sh` in this folder. It shows only the lines that differ.

This folder is generated from the lesson by `tools/exercises.mjs`; change the lesson and `exercise.json`, not these files.
