class Main {
	/* silent: what a macro prints would appear while compiling */
	static macro function run() {
		Sys.putEnv("HXL_TEST_M", "set in a macro");
		var seen = Sys.command("test \"$HXL_TEST_M\" = 'set in a macro'"), code = Sys.command("exit", ["4"]);
		return macro $v{[seen, code]};
	}
	static function main()
		trace(run(), Sys.getEnv("HXL_TEST_M"));
}
