class Arr implements ArrayAccess<Int> { public var length:Int; public function new() length = 0; }
class Sub extends Arr {}
class Gen<T> implements ArrayAccess<T> { public var length(default, null):Int = 0; public function new() {} }
class NoLen implements ArrayAccess<Int> { public function new() {} }
class Main {
  static function f(a:Arr, g:Gen<String>) { for (i in a) (i : Int); for (s in g) (s : String); (g[0] : String); (a[1] : Int); }
  static function main() { for (x in new Arr()) trace(x); for (x in new Gen<String>()) trace(x); trace([for (x in new Gen<Int>()) x], "ok"); }
}
