using Main.CT; using Main.AT;
class CT { public static function iterator(m:C):Iterator<Int> return [7, 8].iterator(); }
class AT { public static function iterator(m:A):Iterator<Int> return [9].iterator(); }
class KT { public static function iterator(m:C, extra:Int):Iterator<Int> return [1].iterator(); }
class C implements ArrayAccess<String> { public var length:Int; public function new() {} }
abstract A(String) from String { public var length(get, never):Int; function get_length() return this.length; @:arrayAccess function get(i:Int) return this.charAt(i); }
class Main { static function main() {
  for (i in (null:C)) trace(i + 1);
  for (i in new C()) trace(i + 1);
  for (i in ("hello":A)) trace(i + 1);
  trace([for (i in (null:C)) i]);
} }
