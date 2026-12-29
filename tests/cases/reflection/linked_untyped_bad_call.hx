class Main {
	static function load():Dynamic return {kids: []};
	static function main() {
		var r = load();
		r.kids.push(r);
		trace(r.kids.length);
	}
}
