import haxe.macro.Context;
typedef A<@:const T> = String;
class Main { macro static function ts(e) return macro $v{haxe.macro.TypeTools.toString(Context.typeExpr(e).t)}; static function main() { trace(ts((null:A<["t", (1), (untyped 1), -1, {a:1}, 'x']>))); } }
