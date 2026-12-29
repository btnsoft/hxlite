class Main { macro static function c() { throw haxe.macro.Context.getLocalClass(); } static function main() { c(); } }
