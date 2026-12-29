class Main { macro static function c() { throw haxe.macro.Context.getType("Int"); } static function main() { c(); } }
