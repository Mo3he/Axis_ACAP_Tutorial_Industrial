# Exercise: 01-modbus-server

This is the lesson's app with 6 pieces taken out. Fill in each TODO, then build and install it as in the lesson. The [lesson](../README.md#build-it-yourself) explains each step; the finished code is in [../app](../app).

1. `app/main.cpp`: Fill the four input registers, as in the register map at the top: the temperature in tenths of a degree, the load in hundredths, then the uptime's high 16 bits and its low 16 bits. Round with + 0.5.
2. `app/main.cpp`: Return the 16-bit number at p. Modbus is big-endian: p[0] is the high byte, p[1] the low byte.
3. `app/main.cpp`: Append value to out as two bytes, high byte first.
4. `app/main.cpp`: Refuse a request that reaches past the last address (start + count more than size) with exception 2, ILLEGAL_ADDRESS.
5. `app/main.cpp`: Refuse a limit above 150 °C, the setting's range, with exception 3, ILLEGAL_VALUE.
6. `app/main.cpp`: Start the answer with its 7-byte header: the request's transaction id (header[0] and header[1]), the protocol id 0 (two bytes), the length of what follows (the unit id and the reply) with put16(), and the unit id, header[6].

This folder is generated from the lesson by `tools/exercises.mjs`; change the lesson and `exercise.json`, not these files.
