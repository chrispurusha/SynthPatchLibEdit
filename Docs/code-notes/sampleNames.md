# sampleNames.c

## 1. Banks
The Kronos lists its sample banks itself (func 30 kind 0: id, type, short and long name), in the order it shows them. Mono and stereo samples of a
bank are two lists, and the id a parameter holds says which: its last byte is one higher for stereo. So each bank is two choices, "EXs1" and
"EXs1 St". Banks of type 1, 4 and 5 (the sampling session, unknown, and its old alias) are offered but their samples are not named.

## 2. Names
Kinds 1 to 4 are mono and stereo multisamples, mono and stereo drum samples: number, 24 characters, start offsets. A list is asked for when a name
from it is first wanted for drawing, once a connection, and published whole, so the drawing thread never sees half of one. They are kept until the
app quits.
