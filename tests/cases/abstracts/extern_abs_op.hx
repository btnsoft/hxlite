extern abstract A(String) from String to String { @:op(A += B) static function aa(a:A, b:String):A; }
class Main { static function main() { var s:A = 'hello'; s += "x"; trace(s); } }
