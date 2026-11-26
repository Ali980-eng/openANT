#include "cformat/structure.h"

// err for errors, token type compiler instruction
// " for start and the end of strings, token type string label
// # for syscall and for the compiler calls for example: # openwindow, #<path>, token type compiler instruction
// $ for comments, token type compiler instruction
// % for mod, token type math operator
// & and operator, token type logic operator
// ' for one char, token type char label
// () for jump to labels: (loop1), token type compiler instruction
// * multiplication, token type math operator
// + for addition, token type math operator
// , for bit instructions examples: myage,
// - for subtraction, token type math operator
// . for floating numbers, token type math opertor
// / for division, token type math operator
// 0-9 numbers, token type number
// : for labels example: loop1:, token type source location
// ; break the current line, token type compiler instruction
// < lt
// = equal argument
// > gt
// ! not operator, token type logic operator
// ~ close to but maybe equal or nearly equal
// ? for if example: ? condition ~ do this : else do that
// @ for procedures names example: @ name {code}
// | or operator, token type logic operator
// {} for loops example loop1:
//                      {condition ~ loop1 : break}
//                      break:
//                      this will be equal to:
//                      loop2:
//                      ? condition ~ (loop2) : (break)
//                      break:
// [] for direct access to the memory example: [0] -> the element zero in the memory [1000] the element 1000 in the memory
// b -> boolean value, token type is dataType
// c -> char value, token type is dataType
// u8 -> for unsigend integers, token type is dataType
// u16 -> for unsigend integers
// u32 -> for unsigend integers
// u64 -> for unsigend integers
// i8 -> for sigend integers
// i16 -> for sigend integers
// i32 -> for sigend integers
// i64 -> for sigend integers
// f32, f64 -> for floting pointers, token type is dataType
// str -> string value
// arr -> array value
// no type checking and no objects
main_empty {
    return 0;
}