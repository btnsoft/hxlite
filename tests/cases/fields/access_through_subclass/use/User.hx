package use;
@:access(ev.Sub) class User {
	public function new() {}
	public function go(s:ev.Sub) { s.type = "b"; s.type += "c"; s.count++; Sys.println(s.type + " " + s.count); }
}
