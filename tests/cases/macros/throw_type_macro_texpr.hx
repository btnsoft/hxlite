import haxe.macro.Context;
class Main { macro static function c(e) { throw Context.typeExpr(e); } static function main() { c(1); } }
