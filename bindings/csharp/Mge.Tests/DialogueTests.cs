// Localization and dialogue (headless, no app).
using Xunit;

namespace Mge.Tests;

public class DialogueTests
{
    private const string Script = "title: Start\n---\n<<set $gold to 5>>\n" +
                                  "Guard: Halt! Who goes there? #line:line_greet\n" +
                                  "<<shake 0.5 \"hard hit\">>\n" +
                                  "-> Bribe him <<if $gold >= 10>>\n    Guard: Fine, pass.\n" +
                                  "-> Talk\n    Guard: Nice try, {$name}.\n    <<jump End>>\n===\n" +
                                  "title: End\n---\nThe gate stays shut.\n===\n";

    [Fact]
    public void LocalizationTranslatesAndPluralizes()
    {
        using var loc = new Localization();
        loc.LoadCsv("key,en,es\nhello,Hello,Hola\napples.one,{n} apple,{n} manzana\napples.other,{n} apples,{n} manzanas\n");
        Assert.Equal("Hello", loc.Tr("hello"));
        Assert.Equal("missing", loc.Tr("missing"));
        Assert.Equal("1 apple", loc.TrPlural("apples", 1));
        Assert.Equal("3 apples", loc.TrPlural("apples", 3));
        loc.Language = "es";
        Assert.Equal("es", loc.Language);
        Assert.Equal("Hola", loc.Tr("hello"));
        var e = Assert.Throws<MgeException>(() => loc.LoadCsv("key,en\n\"unterminated,x\n"));
        Assert.NotEmpty(e.Message);
    }

    [Fact]
    public void DialogueRunsBranchesSavesAndLocalizes()
    {
        Assert.Throws<MgeException>(() => Dialogue.Parse("title: Bad\n---\n<<if>>\n===\n"));
        using var d = Dialogue.Parse(Script);
        Assert.True(d.HasNode("End"));
        Assert.False(d.Start("Nowhere"));
        d.SetString("name", "Ana");
        Assert.True(d.Start("Start"));

        Assert.Equal(DialogueStep.Line, d.Advance());
        Assert.Equal("Guard", d.LineSpeaker);
        Assert.Equal("Halt! Who goes there?", d.LineText);
        Assert.Equal("line_greet", d.LineId);
        Assert.Equal(5.0, d.GetNumber("gold"), 9);

        Assert.Equal(DialogueStep.Command, d.Advance());
        Assert.Equal("shake", d.CommandName);
        Assert.Equal(2, d.CommandArgs.Length);
        Assert.Equal("0.5", d.CommandArgs[0]);

        Assert.Equal(DialogueStep.Options, d.Advance());
        Assert.Equal(DialogueStep.Options, d.CurrentStep);
        Assert.Equal(2, d.OptionCount);
        Assert.Equal("Bribe him", d.OptionText(0));
        Assert.False(d.OptionAvailable(0));
        Assert.True(d.OptionAvailable(1));

        string saved = d.Save();
        Assert.True(saved.Length > 2);
        Assert.Throws<MgeException>(() => d.Choose(5));
        d.Choose(1);
        Assert.Equal(DialogueStep.Line, d.Advance());
        Assert.Equal("Nice try, Ana.", d.LineText);
        Assert.Equal(DialogueStep.Line, d.Advance());
        Assert.Equal("The gate stays shut.", d.LineText);
        Assert.Equal("", d.LineSpeaker);
        Assert.Equal(DialogueStep.End, d.Advance());
        Assert.Equal(1, d.VisitCount("End"));

        Assert.True(d.Restore(saved));
        Assert.Equal(DialogueStep.Options, d.CurrentStep);
        Assert.False(d.Restore("{not json"));

        using var loc = new Localization();
        loc.LoadCsv("key,en,es\nline_greet,Good evening,Buenas noches\n");
        loc.Language = "es";
        d.Localization = loc;
        d.SetBool("seen", true);
        Assert.True(d.GetBool("seen"));
        Assert.True(d.Start("Start"));
        Assert.Equal(DialogueStep.Line, d.Advance());
        Assert.Equal("Buenas noches", d.LineText);
        d.Localization = null;
    }
}
