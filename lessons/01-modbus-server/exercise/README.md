# Exercise: 01-modbus-server

This is the lesson's app with 6 pieces taken out. Fill in each TODO, then build and install it as in the lesson. The [lesson](../README.md#build-it-yourself) explains each step; the finished code is in [../app](../app).

1. `app/main.cpp`: Fill the four input registers, as in the register map at the top: the temperature in tenths of a degree, the load in hundredths, then the uptime's high 16 bits and its low 16 bits. Round with + 0.5.

   <details><summary>Hint</summary>

   Each register holds 16 bits, so the 32-bit uptime takes two: `>> 16` gives the high half and `& 0xffff` the low one. Cast each value to uint16_t.

   </details>

2. `app/main.cpp`: Return the 16-bit number at p. Modbus is big-endian: p[0] is the high byte, p[1] the low byte.

   <details><summary>Hint</summary>

   Shift the high byte left by 8 and combine it with the low byte using `|`.

   </details>

3. `app/main.cpp`: Append value to out as two bytes, high byte first.

   <details><summary>Hint</summary>

   push_back() adds one byte; `>> 8` gives the high byte and `& 0xff` the low one.

   </details>

4. `app/main.cpp`: Refuse a request that reaches past the last address (start + count more than size) with exception 2, ILLEGAL_ADDRESS.

   <details><summary>Hint</summary>

   start and count come from the request; size is how many registers or inputs this table has. fail() builds the exception reply.

   </details>

5. `app/main.cpp`: Refuse a limit above 150 °C, the setting's range, with exception 3, ILLEGAL_VALUE.

   <details><summary>Hint</summary>

   The limit is in whole degrees in the request. Check it before you store it, so a refused write changes nothing.

   </details>

6. `app/main.cpp`: Start the answer with its 7-byte header: the request's transaction id (header[0] and header[1]), the protocol id 0 (two bytes), the length of what follows (the unit id and the reply) with put16(), and the unit id, header[6].

   <details><summary>Hint</summary>

   The length counts the bytes after it: one for the unit id plus the reply. Put the two zero bytes of the protocol id in when you make the vector, then use put16() for the length and push_back() for the unit id.

   </details>


To compare your files with the lesson's, run `./check.sh` in this folder. It shows only the lines that differ.

This folder is generated from the lesson by `tools/exercises.mjs`; change the lesson and `exercise.json`, not these files.
