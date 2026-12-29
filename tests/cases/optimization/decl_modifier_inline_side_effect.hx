enum abstract Label(String) {
    var Text = { inline function read() { Sys.println("effect"); return "hello"; } read(); };
}
class Main { static function main() Sys.println(Label.Text); }
