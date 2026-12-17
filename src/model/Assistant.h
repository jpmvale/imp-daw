#pragma once
#include <JuceHeader.h>

namespace imp
{
    class Project;
    namespace SampleLibrary { class Library; }

    /** The tools the production assistant uses to read and change the open project.
        Kept apart from the conversation so the tests can run them without the network. */
    namespace AssistantTools
    {
        struct Context
        {
            Project& project;
            SampleLibrary::Library* library = nullptr;   // search_sounds / add_sound (null: not available)
            juce::Array<juce::File> sounds;              // ids handed out by search_sounds: "s0", "s1"...
        };

        /** The tools as the API's "tools" array. The same on every request of a run, so the
            start of the request can be cached. */
        juce::var getDefinitions();

        struct Result
        {
            juce::String content;   // what goes back to Claude (JSON or text)
            bool error = false;
            juce::String summary;   // one line for the user ("Andamento: 100 BPM"); empty for reads
        };

        /** Runs a tool (message thread). Changes go into the current undo transaction. */
        Result run (Context&, const juce::String& name, const juce::var& input);
    }

    /** The production assistant: a chat with Claude (Anthropic's API) that can read and change
        the open project through AssistantTools. The user brings their own API key; nothing is
        sent until they write to it. Each answer that changes the project is one undo step. */
    class Assistant
    {
    public:
        //==============================================================================
        struct Settings
        {
            static juce::File getFile();                   // <app data>/Imp/assistente.xml
            static void setFile (const juce::File&);       // tests
            /** The saved key, else the ANTHROPIC_API_KEY environment variable. */
            static juce::String getApiKey();
            static bool hasSavedKey();
            static void setApiKey (const juce::String&);   // empty forgets it
        };

        static constexpr const char* model = "claude-opus-5-5";
        static constexpr const char* apiUrl = "https://api.anthropic.com/v1/messages";
        static constexpr int maxSteps = 16;   // requests for one message (tool rounds)

        //==============================================================================
        struct Request  { juce::String url, headers, body; };
        struct Response { int status = 0; juce::String body; bool networkError = false; };
        /** Sends a request and waits for the answer, on a background thread. The default
            goes over HTTPS; the tests answer with scripted responses. */
        using Transport = std::function<Response (const Request&)>;

        struct Entry
        {
            enum class Type { user, assistant, action, error, notice };
            Type type;
            juce::String text;
        };

        Assistant (Project&, std::function<SampleLibrary::Library*()> getLibrary = {});
        ~Assistant();

        void setTransport (Transport);

        /** Sends the user's message; the answer arrives later (onChange). */
        void send (const juce::String& text);
        /** Sends the conversation again after an error. */
        void retry();
        bool canRetry() const;
        /** Stops waiting for the answer (it's dropped). */
        void stop();
        /** A new conversation. */
        void reset();

        bool isBusy() const                               { return busy; }
        const std::vector<Entry>& getEntries() const      { return entries; }
        std::function<void()> onChange;                    // message thread

        // For the tests
        const juce::Array<juce::var>& getMessages() const  { return messages; }
        Request buildRequest (const juce::String& apiKey) const;
        int getNumRequestsSent() const                    { return numRequests; }
        static juce::String getSystemPrompt();

    private:
        struct Worker;
        Project& project;
        std::function<SampleLibrary::Library*()> getLibrary;
        Transport transport;
        AssistantTools::Context context;
        juce::Array<juce::var> messages;     // the API conversation, sent back unchanged
        std::vector<Entry> entries;          // what the window shows
        std::unique_ptr<Worker> worker;
        bool busy = false, lastFailed = false, transactionStarted = false;
        int steps = 0, numRequests = 0, generation = 0;

        void sendRequest();
        void handleResponse (int requestGeneration, const Response&);
        void answerUnrunTools (const juce::var& content, const juce::String& why);
        void add (Entry::Type, const juce::String&);
        void finish();
        void changed();

        JUCE_DECLARE_WEAK_REFERENCEABLE (Assistant)
        JUCE_DECLARE_NON_COPYABLE (Assistant)
    };
}
