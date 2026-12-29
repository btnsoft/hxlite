import haxe.macro.Context;
class Main { macro static function c(e) { throw Context.typeof(e); return e; } static function main() { c({a:1}); } }
