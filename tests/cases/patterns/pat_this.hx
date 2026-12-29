enum E { A(s:String); }
class Main { static function main() {} function f(e:E) switch e { case A(this): case _: } }
