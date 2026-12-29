class Main {
	static macro function probe() {
		var p = new sys.io.Process("printf", ["macro output"]);
		var out = p.stdout.readAll().toString();
		p.exitCode();
		p.close();
		return macro $v{out};
	}
	static function main() Sys.println(probe());
}
