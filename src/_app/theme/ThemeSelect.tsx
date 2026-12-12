'use client';

import { type JSX, use } from 'react';
import { IconButton } from '@/shared/ui/IconButton';
import ThemeContext from './ThemeContext.tsx';
import { Theme } from './theme.ts';

function ThemeSelect(): JSX.Element {
  const { toggleTheme, currentThemeValue } = use(ThemeContext);

  const CurrentThemeIcon = Theme[currentThemeValue].icon;

  return (
    <IconButton
      inputId="theme-icon-button"
      isCheckboxControlled={true}
      onChangeIconButton={toggleTheme}
    >
      <CurrentThemeIcon />
    </IconButton>
  );
}

export default ThemeSelect;
