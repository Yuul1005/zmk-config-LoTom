# LoTom user-config module. Hardware and DYA Studio features are supplied by
# the modules pinned in config/west.yml.

if(CONFIG_LOTOM_MOUSE_KEY_EXTEND)
  target_sources(app PRIVATE src/mouse_key_extend.c)
endif()
