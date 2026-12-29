class Main {
    static function send(v:{done:Int}) Sys.println(v.done);
    static function accept(v:Int) Sys.println(v);
    static function take(f:{done:Int,result:Int}->Void) f({done:1,result:4});
    static function progress(e) { var x:Int=e.result; send(e); }
    static function main() { progress({done:1,result:4}); }
}
