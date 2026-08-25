# On-disk format

The database is a sequence of records with no global file header. All integers
are unsigned and little-endian.

| Offset | Size | Field |
| ---: | ---: | --- |
| 0 | 4 | ASCII magic `KVS1` |
| 4 | 1 | Format version (`1`) |
| 5 | 1 | Operation (`1` = put, `2` = delete) |
| 6 | 2 | Reserved, must be zero |
| 8 | 4 | Key length |
| 12 | 4 | Value length; zero for delete |
| 16 | 4 | CRC-32 checksum |
| 20 | key length | Key bytes |
| variable | value length | Value bytes |

The checksum is the standard reflected CRC-32 used by gzip and Ethernet
(polynomial `0xEDB88320`, initial and final XOR `0xFFFFFFFF`). Its input is the
12 bytes from version through value length followed by the key and value bytes.
The magic and checksum field itself are not included.

Keys and values are opaque byte strings at the library layer. Keys must contain
at least one byte and are limited to 1 MiB. Values may be empty and are limited
to 64 MiB. These limits are checked before allocating memory while replaying a
database.

There is no end marker. The last byte of the final complete record is the end of
the database. This lets recovery distinguish a torn tail from corruption that
would otherwise cause valid later records to be skipped.
