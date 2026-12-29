abstract A(Int) from Int { @:op(a.b) function r(n:String) return n; @:op(a.b) function w(n:String, v:Int) return v; }
class Main { static function main() { var a:A = 3; trace(a.foo); a.bar = 2; a.bar = "x"; } }
