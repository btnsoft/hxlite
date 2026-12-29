import haxe.macro.Context;
class Main { macro static function c(e) { throw Context.typeof(e); } static function main() { c(new Main()); } function new() {} }
