class Main {
	static function main() {
		var p = new sys.io.Process("printf hello; printf problem >&2; exit 23");
		Sys.println(p.stdout.readAll().toString());
		Sys.println(p.stderr.readAll().toString());
		Sys.println(p.exitCode());
		p.close();
	}
}
