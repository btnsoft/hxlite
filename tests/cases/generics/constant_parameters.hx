import haxe.Constraints.Function;
abstract EC<@:const R>(Int) from Int {}
class G<@:const T> { public function new() {} }
class O6 { public static function run() { var a:EC<"a"> = 1; var b:EC<"b"> = a; var c:EC<5> = b; trace(c); var g:G<"x"> = new G<"y">(); var h:G<1> = g; } }
abstract EA<T:Function, @:const R:EReg>(T) { @:from static function fromFunction<T:Function>(v:T):EA<T, ~//> return cast v; public function get() return this; }
abstract EB<@:const R:EReg>(Int) from Int {}
class Main { static function main() { O6.run(); var t:EA<Int->Int, ~/foo/i> = a -> a + a; trace(t.get()(2)); var a:EB<~/a/> = 1; var b:EB<~/b/> = a; trace(b); } }
