class Main {
    static function take(e) {
        var alias = e;
        var title = alias.title;
        var copy:{title:String} = e;
        alias.title = "new";
    }
    static function main() take({title:"old"});
}
