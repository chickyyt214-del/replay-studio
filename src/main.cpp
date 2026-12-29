        add("Studio", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->openStudio();
        });
        if (s.replaying) add("Exit", [this, layer] {
            auto game = layer;
            this->onResume(nullptr);
            game->studioStopReplay();
        });
    }
};
