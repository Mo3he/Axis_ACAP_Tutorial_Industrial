# Exercise: 03-opcua-server

This is the lesson's app with 6 pieces taken out. Fill in each TODO, then build and install it as in the lesson. The [lesson](../README.md#build-it-yourself) explains each step; the finished code is in [../app](../app).

1. `app/main.cpp`: Add the variable with UA_Server_addVariableNode(): its node id node(app, name), its parent node(app, "Camera"), the reference HasComponent, the browse name UA_QUALIFIEDNAME(app.ns, ...) of name, the type BaseDataVariableType, and attributes.
2. `app/main.cpp`: Put value in a UA_Variant with UA_Variant_setScalar() and write it to the variable node(app, name) with UA_Server_writeValue(), which copies it.
3. `app/main.cpp`: Refuse a write that isn't one Int32 with UA_STATUSCODE_BADTYPEMISMATCH: check value->hasValue and UA_Variant_hasScalarType().
4. `app/main.cpp`: Refuse a limit below 0 or above 150 °C with UA_STATUSCODE_BADOUTOFRANGE: the client sees why.
5. `app/main.cpp`: Give the server its turn with UA_Server_run_iterate(), without waiting (false): it accepts connections and answers requests.
6. `app/main.cpp`: Write the four readings into their variables with set_value(), each with its type: UA_TYPES_DOUBLE, UA_TYPES_DOUBLE, UA_TYPES_UINT32 and UA_TYPES_BOOLEAN.

This folder is generated from the lesson by `tools/exercises.mjs`; change the lesson and `exercise.json`, not these files.
