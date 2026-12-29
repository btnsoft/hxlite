class Main {
	static function load():Dynamic return {next: null};
	static function main() {
		var r = load();
		r.next = r;
	}
}
