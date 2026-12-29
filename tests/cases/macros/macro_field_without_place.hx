class Build {
	macro static public function b():Array<haxe.macro.Expr.Field>
		return [{name: "a", kind: FVar(macro :Int, null), pos: null}];
}
#if !macro @:build(Build.b()) #end class Main { static function main() {} }
