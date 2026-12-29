import haxe.macro.Context;
class Main { macro static function c(e) { var t = throw Context.typeof(e); return e; } static function main() { c({a:1}); } }
