class Main {
	static function main() {
		var p = new sys.io.Process("hxl_absent_program_7191", []);
		Sys.println(p.exitCode());
		Sys.println(p.stderr.readLine());
		p.close();
	}
}
