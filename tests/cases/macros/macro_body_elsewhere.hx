class Main {
	macro static function size(...all:haxe.macro.Expr):haxe.macro.Expr
	#if macro
	{ return macro $v{all.length}; }
	#else
	;
	#end
	static function main() trace(size(1, 2, 3));
}
