class P { /** d **/ @x function new(a:Int, b = 2, @q ?c:String) {} }
@:rtti
class S1 extends P { }
@:rtti class S2 extends S1 { var k = 1; }
class G<T> { public function new(t:T) {} }
@:rtti class S3 extends G<Int> {}
@:rtti class S4<U> extends G<U> { static var q = 1; }
@:rtti class S5 { static var q = 1; dynamic function dd() {} }
@:rtti class S6 { var q(default, null) = 1; }
class E0 {} @:rtti class S7 extends E0 {}
@:rtti extern class S8 { var a:Int; function new(a:Int):Void; }
@:rtti interface I { var a(get, never):Int; var b(get, set):String; function z():Void; var c(never, set):Int; }
@:rtti interface I2 { var a(get, never):Int; function get_a():Int; var d(default, set):Int;  }
@:rtti class X extends haxe.Exception {}
class Main { static function main() for (c in ([S1, S2, S3, S4, S5, S6, S7, I, I2, X] : Array<Dynamic>)) Sys.println(c.__rtti); }
